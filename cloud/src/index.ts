export interface Env {
  DB: D1Database;
  API_KEY?: string;
}

interface ScorePayload {
  device_id?: string;
  nickname?: string;
  game_id?: string;
  high_score?: number;
  score?: number; // 兼容字段：若仅传 score 则按 high_score 处理
  play_count?: number;
  total_coins?: number;
  coins?: number; // 兼容字段
}

interface LeaderboardRow {
  device_id: string;
  nickname: string;
  high_score: number;
  play_count: number;
  total_coins: number;
  updated_at: string;
}

const VALID_GAMES = new Set(["dino", "snake", "tetris", "mario"]);
const MAX_REASONABLE_SCORE = 10_000_000;
const MAX_REASONABLE_COINS = 1_000_000;

const CORS_HEADERS: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Allow-Headers": "Content-Type, X-Retro-Key",
};

function jsonResponse(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      ...CORS_HEADERS,
    },
  });
}

function sanitizeNickname(raw: unknown): string {
  if (typeof raw !== "string") return "RetroGeek";
  const trimmed = raw.trim().replace(/[\r\n\t<>"]/g, "");
  if (!trimmed) return "RetroGeek";
  return trimmed.slice(0, 24);
}

function isValidDeviceId(id: unknown): id is string {
  if (typeof id !== "string") return false;
  return /^[a-zA-Z0-9_-]{6,64}$/.test(id);
}

function toSafeInt(val: unknown, fallback = 0, max = MAX_REASONABLE_SCORE): number {
  if (typeof val !== "number" || !Number.isFinite(val)) return fallback;
  const n = Math.floor(val);
  if (n < 0) return 0;
  return Math.min(n, max);
}

async function handlePostScore(request: Request, env: Env): Promise<Response> {
  // 可选 API Key 鉴权
  if (env.API_KEY && env.API_KEY.trim().length > 0) {
    const provided = request.headers.get("X-Retro-Key") ?? "";
    if (provided !== env.API_KEY.trim()) {
      return jsonResponse({ ok: false, error: "unauthorized" }, 401);
    }
  }

  let body: ScorePayload;
  try {
    body = (await request.json()) as ScorePayload;
  } catch {
    return jsonResponse({ ok: false, error: "invalid_json" }, 400);
  }

  const gameId = typeof body.game_id === "string" ? body.game_id.trim().toLowerCase() : "";
  if (!VALID_GAMES.has(gameId)) {
    return jsonResponse(
      { ok: false, error: "invalid_game_id", allowed: Array.from(VALID_GAMES) },
      400
    );
  }

  if (!isValidDeviceId(body.device_id)) {
    return jsonResponse({ ok: false, error: "invalid_device_id" }, 400);
  }

  const deviceId = body.device_id;
  const nickname = sanitizeNickname(body.nickname);
  const highScore = toSafeInt(body.high_score ?? body.score, 0, MAX_REASONABLE_SCORE);
  const playCount = Math.max(1, toSafeInt(body.play_count, 1, MAX_REASONABLE_COINS));
  const totalCoins = toSafeInt(body.total_coins ?? body.coins, 0, MAX_REASONABLE_COINS);

  // 1. UPSERT 用户记录
  await env.DB.prepare(
    `INSERT INTO users (device_id, nickname, created_at, last_active_at)
     VALUES (?, ?, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)
     ON CONFLICT(device_id) DO UPDATE SET
       nickname = excluded.nickname,
       last_active_at = CURRENT_TIMESTAMP`
  )
    .bind(deviceId, nickname)
    .run();

  // 2. 幂等 UPSERT 战绩记录（采用 MAX 保证重试不重复累加）
  await env.DB.prepare(
    `INSERT INTO leaderboards (game_id, device_id, high_score, play_count, total_coins, updated_at)
     VALUES (?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
     ON CONFLICT(game_id, device_id) DO UPDATE SET
       high_score  = MAX(leaderboards.high_score, excluded.high_score),
       play_count  = MAX(leaderboards.play_count, excluded.play_count),
       total_coins = MAX(leaderboards.total_coins, excluded.total_coins),
       updated_at  = CURRENT_TIMESTAMP`
  )
    .bind(gameId, deviceId, highScore, playCount, totalCoins)
    .run();

  // 3. 查询最新云端记录与当前排名
  const saved = await env.DB.prepare(
    `SELECT high_score, play_count, total_coins, updated_at
     FROM leaderboards
     WHERE game_id = ? AND device_id = ?`
  )
    .bind(gameId, deviceId)
    .first<{ high_score: number; play_count: number; total_coins: number; updated_at: string }>();

  const effectiveScore = saved?.high_score ?? highScore;

  const rankRow = await env.DB.prepare(
    `SELECT COUNT(*) + 1 AS rank
     FROM leaderboards
     WHERE game_id = ? AND high_score > ?`
  )
    .bind(gameId, effectiveScore)
    .first<{ rank: number }>();

  return jsonResponse({
    ok: true,
    game_id: gameId,
    device_id: deviceId,
    nickname,
    high_score: effectiveScore,
    play_count: saved?.play_count ?? playCount,
    total_coins: saved?.total_coins ?? totalCoins,
    rank: rankRow?.rank ?? 1,
    updated_at: saved?.updated_at ?? new Date().toISOString(),
  });
}

async function queryGameLeaderboard(
  env: Env,
  gameId: string,
  limit: number
): Promise<Array<LeaderboardRow & { rank: number }>> {
  const result = await env.DB.prepare(
    `SELECT l.device_id,
            COALESCE(u.nickname, 'RetroGeek') AS nickname,
            l.high_score,
            l.play_count,
            l.total_coins,
            l.updated_at
     FROM leaderboards l
     LEFT JOIN users u ON l.device_id = u.device_id
     WHERE l.game_id = ?
     ORDER BY l.high_score DESC, l.updated_at ASC
     LIMIT ?`
  )
    .bind(gameId, limit)
    .all<LeaderboardRow>();

  return (result.results ?? []).map((row, idx) => ({
    rank: idx + 1,
    ...row,
  }));
}

async function handleGetLeaderboard(url: URL, env: Env): Promise<Response> {
  const gameParam = (url.searchParams.get("game") ?? "").trim().toLowerCase();
  const limitRaw = Number.parseInt(url.searchParams.get("limit") ?? "10", 10);
  const limit = Number.isFinite(limitRaw) ? Math.min(Math.max(limitRaw, 1), 50) : 10;

  if (!gameParam || gameParam === "all") {
    const games: Record<string, Array<LeaderboardRow & { rank: number }>> = {};
    for (const g of VALID_GAMES) {
      games[g] = await queryGameLeaderboard(env, g, limit);
    }
    return jsonResponse({ ok: true, game: "all", limit, games });
  }

  if (!VALID_GAMES.has(gameParam)) {
    return jsonResponse(
      { ok: false, error: "invalid_game_id", allowed: Array.from(VALID_GAMES) },
      400
    );
  }

  const entries = await queryGameLeaderboard(env, gameParam, limit);
  return jsonResponse({
    ok: true,
    game: gameParam,
    limit,
    entries,
  });
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: CORS_HEADERS });
    }

    const url = new URL(request.url);
    const path = url.pathname.replace(/\/+$/, "") || "/";

    try {
      if (request.method === "GET" && (path === "/" || path === "/api/health")) {
        return jsonResponse({
          ok: true,
          service: "retro-arcade-cloud",
          version: "1.0.0",
          endpoints: ["GET /api/health", "POST /api/score", "GET /api/leaderboard?game=dino"],
        });
      }

      if (request.method === "POST" && path === "/api/score") {
        return await handlePostScore(request, env);
      }

      if (request.method === "GET" && path === "/api/leaderboard") {
        return await handleGetLeaderboard(url, env);
      }

      return jsonResponse({ ok: false, error: "not_found", path }, 404);
    } catch (err) {
      const message = err instanceof Error ? err.message : "internal_error";
      return jsonResponse({ ok: false, error: "internal_error", detail: message }, 500);
    }
  },
};
