export interface Env {
  DB: D1Database;
  API_KEY?: string;
}

type GameId = "dino" | "snake" | "tetris" | "mario";
type LeaderboardScope = "weekly" | "alltime";

interface RunParamKey {
  map_size: string;
  speed_tier: string;
  accel_bps: number;
}

interface WeekInfo {
  week_id: string;
  seconds_until_reset: number;
  server_time: number;
}

interface AccountRow {
  account_id: string;
  public_id: string;
  nickname: string;
  profile_json: string;
  profile_updated_at: number;
}

interface PersonalRecordRow {
  game_id: string;
  map_size: string;
  speed_tier: string;
  accel_bps: number;
  high_score: number;
  play_count: number;
  total_coins: number;
  best_cleared: number;
  updated_at?: string;
}

interface WeeklyRecordRow extends PersonalRecordRow {
  week_id: string;
}

interface AccountLinkPayload {
  sync_code?: string;
  mode?: string;
  device_id?: string;
  nickname?: string;
  profile_json?: string;
  profile_updated_at?: number;
}

interface ProfilePayload {
  sync_code?: string;
  device_id?: string;
  nickname?: string;
  profile_json?: string;
  profile_updated_at?: number;
}

interface ScorePayload {
  sync_code?: string;
  device_id?: string;
  nickname?: string;
  game_id?: string;
  map_size?: string;
  speed_tier?: string;
  accel_bps?: number;
  high_score?: number;
  score?: number;
  play_count?: number;
  total_coins?: number;
  coins?: number;
  best_cleared?: number | boolean;
  week_id?: string;
  weekly_high_score?: number;
  weekly_play_count?: number;
  weekly_coins?: number;
  weekly_cleared?: number | boolean;
}

interface OverallQueryRow {
  account_id: string;
  public_id: string;
  nickname: string;
  game_id: string;
  high_score: number;
  play_count: number;
  total_coins: number;
  updated_at: string;
}

interface GameBoardRow {
  public_id: string;
  nickname: string;
  high_score: number;
  play_count: number;
  total_coins: number;
  best_cleared: number;
  updated_at: string;
}

interface LegacyBoardRow {
  device_id: string;
  public_id: string;
  nickname: string;
  high_score: number;
  play_count: number;
  total_coins: number;
  updated_at: string;
}

const VALID_GAMES: readonly GameId[] = ["dino", "snake", "tetris", "mario"];
const VALID_GAME_SET = new Set<string>(VALID_GAMES);
const VALID_MAP_SIZES = new Set<string>(["small", "medium", "large"]);
const VALID_SPEED_TIERS = new Set<string>(["low", "medium", "high", "extra_high"]);
const SYNC_CODE_RE = /^RETRO-[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{4}-[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{4}$/;
const SYNC_CODE_ALPHABET = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
const WEEK_ID_RE = /^\d{4}-W(0[1-9]|[1-4]\d|5[0-3])$/;

const MAX_REASONABLE_SCORE = 10_000_000;
const MAX_REASONABLE_COINS = 1_000_000;
const MAX_PROFILE_JSON_BYTES = 16_384;
const MAX_NICKNAME_UTF8_BYTES = 24;
const MAX_RETURNED_RECORDS = 256;

const CORS_HEADERS: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Allow-Headers": "Content-Type, X-Retro-Key, X-Retro-Sync-Code",
};

const utf8Encoder = new TextEncoder();

function jsonResponse(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      ...CORS_HEADERS,
    },
  });
}

function checkApiKey(request: Request, env: Env): Response | null {
  if (env.API_KEY && env.API_KEY.trim().length > 0) {
    const provided = request.headers.get("X-Retro-Key") ?? "";
    if (provided !== env.API_KEY.trim()) {
      return jsonResponse({ ok: false, error: "unauthorized" }, 401);
    }
  }
  return null;
}

async function parseJsonObject<T extends object>(request: Request): Promise<T | null> {
  try {
    const parsed: unknown = await request.json();
    if (parsed === null || typeof parsed !== "object" || Array.isArray(parsed)) {
      return null;
    }
    return parsed as T;
  } catch {
    return null;
  }
}

function extractSyncCode(request: Request, bodySyncCode: unknown): string {
  const hdr = request.headers.get("X-Retro-Sync-Code");
  if (hdr && hdr.trim().length > 0) {
    return normalizeSyncCode(hdr);
  }
  return normalizeSyncCode(bodySyncCode);
}

// ---------- Pure Integer UTC+8 ISO Week Engine (matches C++ CloudTypes.h) ----------

function civilFromDays(daysSinceEpoch: number): { year: number; month: number; day: number } {
  const z = daysSinceEpoch + 719468;
  const era = Math.floor(z / 146097);
  const doe = z - era * 146097;
  const yoe = Math.floor(
    (doe - Math.floor(doe / 1460) + Math.floor(doe / 36524) - Math.floor(doe / 146096)) / 365
  );
  const yBase = yoe + era * 400;
  const doy = doe - (365 * yoe + Math.floor(yoe / 4) - Math.floor(yoe / 100));
  const mp = Math.floor((5 * doy + 2) / 153);
  const day = doy - Math.floor((153 * mp + 2) / 5) + 1;
  const month = mp < 10 ? mp + 3 : mp - 9;
  const year = yBase + (month <= 2 ? 1 : 0);
  return { year, month, day };
}

function daysFromCivil(year: number, month: number, day: number): number {
  const yAdj = year - (month <= 2 ? 1 : 0);
  const era = Math.floor(yAdj / 400);
  const yoe = yAdj - era * 400;
  const mAdj = month > 2 ? month - 3 : month + 9;
  const doy = Math.floor((153 * mAdj + 2) / 5) + day - 1;
  const doe = yoe * 365 + Math.floor(yoe / 4) - Math.floor(yoe / 100) + doy;
  return era * 146097 + doe - 719468;
}

export function getUtc8WeekInfo(unixSec = Math.floor(Date.now() / 1000)): WeekInfo {
  const sec = Math.floor(unixSec);
  const cstSec = sec + 8 * 3600;
  const days = Math.floor(cstSec / 86400);
  const secOfDay = cstSec - days * 86400;
  const mon0 = (((days + 3) % 7) + 7) % 7; // 0 = Mon .. 6 = Sun
  const secondsUntilReset = (7 - mon0) * 86400 - secOfDay;

  const thuDays = days + (3 - mon0);
  const thuCivil = civilFromDays(thuDays);
  const jan1Days = daysFromCivil(thuCivil.year, 1, 1);
  const isoWeek = Math.floor((thuDays - jan1Days) / 7) + 1;

  const yearStr = String(thuCivil.year).padStart(4, "0");
  const weekStr = String(isoWeek).padStart(2, "0");
  return {
    week_id: `${yearStr}-W${weekStr}`,
    seconds_until_reset: secondsUntilReset,
    server_time: sec,
  };
}

// ---------- Normalization & Sanitization Helpers ----------

function utf8ByteLength(str: string): number {
  return utf8Encoder.encode(str).length;
}

function truncateUtf8Bytes(str: string, maxBytes: number): string {
  if (utf8ByteLength(str) <= maxBytes) return str;
  let out = "";
  let bytes = 0;
  for (const ch of str) {
    const chBytes = utf8ByteLength(ch);
    if (bytes + chBytes > maxBytes) break;
    out += ch;
    bytes += chBytes;
  }
  return out;
}

function sanitizeNickname(raw: unknown): string {
  if (typeof raw !== "string") return "RetroGeek";
  const cleaned = raw.trim().replace(/[\x00-\x1f\x7f<>"]/g, "");
  if (!cleaned) return "RetroGeek";
  const bounded = truncateUtf8Bytes(cleaned, MAX_NICKNAME_UTF8_BYTES).trim();
  return bounded || "RetroGeek";
}

function normalizeSyncCode(raw: unknown): string {
  if (typeof raw !== "string") return "";
  return raw.trim().toUpperCase();
}

function isValidSyncCode(code: string): boolean {
  return SYNC_CODE_RE.test(code);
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

function toSafeUnixTs(val: unknown, fallback = 0): number {
  if (typeof val !== "number" || !Number.isFinite(val)) return fallback;
  const n = Math.floor(val);
  if (n < 0) return 0;
  return Math.min(n, 4_102_444_800); // Year 2100 upper sanity bound
}

function toClearedFlag(gameId: string, val: unknown): number {
  if (gameId !== "mario") return 0;
  if (val === true || val === 1) return 1;
  return 0;
}

function validateProfileJson(raw: unknown): { ok: true; value: string } | { ok: false } {
  if (raw === undefined || raw === null) {
    return { ok: true, value: "{}" };
  }
  if (typeof raw !== "string") {
    return { ok: false };
  }
  if (utf8ByteLength(raw) > MAX_PROFILE_JSON_BYTES) {
    return { ok: false };
  }
  try {
    const parsed: unknown = JSON.parse(raw);
    if (parsed === null || typeof parsed !== "object" || Array.isArray(parsed)) {
      return { ok: false };
    }
    return { ok: true, value: raw };
  } catch {
    return { ok: false };
  }
}

function standardParamKeyForGame(gameId: string): RunParamKey {
  if (gameId === "dino" || gameId === "snake") {
    return { map_size: "medium", speed_tier: "medium", accel_bps: 100 };
  }
  return { map_size: "default", speed_tier: "medium", accel_bps: 100 };
}

function normalizeParamKey(
  gameId: string,
  mapRaw: unknown,
  speedRaw: unknown,
  accelRaw: unknown
): RunParamKey {
  if (gameId === "mario") {
    return { map_size: "default", speed_tier: "medium", accel_bps: 100 };
  }

  let mapSize = "default";
  if (gameId === "dino" || gameId === "snake") {
    const m = typeof mapRaw === "string" ? mapRaw.trim().toLowerCase() : "";
    if (m === "s" || m === "small") mapSize = "small";
    else if (m === "l" || m === "large" || m === "big") mapSize = "large";
    else if (VALID_MAP_SIZES.has(m)) mapSize = m;
    else mapSize = "medium";
  }

  let speedTier = "medium";
  if (typeof speedRaw === "string") {
    const s = speedRaw.trim().toLowerCase();
    if (s === "xhigh" || s === "extra-high" || s === "extra_high") {
      speedTier = "extra_high";
    } else if (VALID_SPEED_TIERS.has(s)) {
      speedTier = s;
    }
  }

  let accelBps = 100;
  if (typeof accelRaw === "number" && Number.isFinite(accelRaw)) {
    accelBps = Math.max(0, Math.min(300, Math.round(accelRaw)));
  } else if (typeof accelRaw === "string" && accelRaw.trim().length > 0) {
    const parsed = Number(accelRaw.trim());
    if (Number.isFinite(parsed)) {
      accelBps = Math.max(0, Math.min(300, Math.round(parsed)));
    }
  }

  return { map_size: mapSize, speed_tier: speedTier, accel_bps: accelBps };
}

function isStandardRankedConfig(gameId: string, key: RunParamKey): boolean {
  const std = standardParamKeyForGame(gameId);
  return (
    key.map_size === std.map_size &&
    key.speed_tier === std.speed_tier &&
    key.accel_bps === std.accel_bps
  );
}

function randomHex(byteCount: number): string {
  const bytes = new Uint8Array(byteCount);
  crypto.getRandomValues(bytes);
  let hex = "";
  for (const b of bytes) {
    hex += b.toString(16).padStart(2, "0").toUpperCase();
  }
  return hex;
}

function generateInternalSyncCode(): string {
  const bytes = new Uint8Array(8);
  crypto.getRandomValues(bytes);
  let part1 = "";
  let part2 = "";
  for (let i = 0; i < 4; i++) {
    part1 += SYNC_CODE_ALPHABET[bytes[i] % SYNC_CODE_ALPHABET.length];
    part2 += SYNC_CODE_ALPHABET[bytes[i + 4] % SYNC_CODE_ALPHABET.length];
  }
  return `RETRO-${part1}-${part2}`;
}

async function findAccountBySyncCode(env: Env, syncCode: string): Promise<AccountRow | null> {
  return await env.DB.prepare(
    `SELECT account_id, public_id, nickname, profile_json, profile_updated_at
     FROM accounts
     WHERE sync_code = ?`
  )
    .bind(syncCode)
    .first<AccountRow>();
}

async function findAccountByAccountId(env: Env, accountId: string): Promise<AccountRow | null> {
  return await env.DB.prepare(
    `SELECT account_id, public_id, nickname, profile_json, profile_updated_at
     FROM accounts
     WHERE account_id = ?`
  )
    .bind(accountId)
    .first<AccountRow>();
}

async function ensureAccountBySyncCode(
  env: Env,
  syncCode: string,
  preferredDeviceId: unknown,
  nicknameRaw: unknown,
  profileJson = "{}",
  profileUpdatedAt = 0
): Promise<AccountRow> {
  const existing = await findAccountBySyncCode(env, syncCode);
  if (existing) {
    await env.DB.prepare(
      `UPDATE accounts SET last_active_at = CURRENT_TIMESTAMP WHERE account_id = ?`
    )
      .bind(existing.account_id)
      .run();
    return existing;
  }

  let accountId = isValidDeviceId(preferredDeviceId) ? preferredDeviceId : `retro-${randomHex(8).toLowerCase()}`;
  const conflictAcc = await findAccountByAccountId(env, accountId);
  if (conflictAcc) {
    accountId = `retro-${randomHex(8).toLowerCase()}`;
  }

  const nickname = sanitizeNickname(nicknameRaw);

  for (let attempt = 0; attempt < 5; attempt++) {
    const publicId = randomHex(4); // 8-char uppercase hex
    try {
      await env.DB.prepare(
        `INSERT INTO accounts
           (account_id, public_id, sync_code, nickname, profile_json, profile_updated_at, created_at, last_active_at)
         VALUES (?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)`
      )
        .bind(accountId, publicId, syncCode, nickname, profileJson, profileUpdatedAt)
        .run();

      return {
        account_id: accountId,
        public_id: publicId,
        nickname,
        profile_json: profileJson,
        profile_updated_at: profileUpdatedAt,
      };
    } catch {
      const raced = await findAccountBySyncCode(env, syncCode);
      if (raced) return raced;
      accountId = `retro-${randomHex(8).toLowerCase()}`;
    }
  }

  const finalCheck = await findAccountBySyncCode(env, syncCode);
  if (finalCheck) return finalCheck;
  throw new Error("failed_to_create_account");
}

async function ensureLegacyAccountByDeviceId(
  env: Env,
  deviceId: string,
  nicknameRaw: unknown
): Promise<AccountRow> {
  const nickname = sanitizeNickname(nicknameRaw);
  const existing = await findAccountByAccountId(env, deviceId);
  if (existing) {
    if (existing.profile_updated_at === 0 && typeof nicknameRaw === "string" && nicknameRaw.trim().length > 0) {
      await env.DB.prepare(
        `UPDATE accounts SET nickname = ?, last_active_at = CURRENT_TIMESTAMP WHERE account_id = ?`
      )
        .bind(nickname, deviceId)
        .run();
      return { ...existing, nickname };
    }
    await env.DB.prepare(
      `UPDATE accounts SET last_active_at = CURRENT_TIMESTAMP WHERE account_id = ?`
    )
      .bind(deviceId)
      .run();
    return existing;
  }

  for (let attempt = 0; attempt < 5; attempt++) {
    const publicId = randomHex(4);
    const syncCode = generateInternalSyncCode();
    try {
      await env.DB.prepare(
        `INSERT INTO accounts
           (account_id, public_id, sync_code, nickname, profile_json, profile_updated_at, created_at, last_active_at)
         VALUES (?, ?, ?, ?, '{}', 0, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)`
      )
        .bind(deviceId, publicId, syncCode, nickname)
        .run();
      return {
        account_id: deviceId,
        public_id: publicId,
        nickname,
        profile_json: "{}",
        profile_updated_at: 0,
      };
    } catch {
      const raced = await findAccountByAccountId(env, deviceId);
      if (raced) return raced;
    }
  }
  throw new Error("failed_to_create_legacy_account");
}

interface BucketFilterSpec {
  scope: LeaderboardScope;
  weekId: string;
  gameId: string;
  paramKey: RunParamKey;
}

interface RankScoreTarget {
  high_score: number;
  best_cleared: number;
  updated_at: string;
  public_id: string;
}

function buildBucketWhere(
  spec: BucketFilterSpec,
  alias = ""
): {
  table: "weekly_records" | "personal_records";
  whereSql: string;
  binds: unknown[];
  includeLegacySnakeDefault: boolean;
} {
  const p = alias ? `${alias}.` : "";
  const table = spec.scope === "weekly" ? "weekly_records" : "personal_records";
  const includeLegacySnakeDefault = spec.gameId === "snake" && spec.paramKey.map_size === "medium";
  const clauses: string[] = [];
  const binds: unknown[] = [];

  if (spec.scope === "weekly") {
    clauses.push(`${p}week_id = ?`);
    binds.push(spec.weekId);
  }
  clauses.push(`${p}game_id = ?`);
  binds.push(spec.gameId);

  if (includeLegacySnakeDefault) {
    clauses.push(`${p}map_size IN ('medium', 'default')`);
  } else {
    clauses.push(`${p}map_size = ?`);
    binds.push(spec.paramKey.map_size);
  }
  clauses.push(`${p}speed_tier = ?`, `${p}accel_bps = ?`);
  binds.push(spec.paramKey.speed_tier, spec.paramKey.accel_bps);

  return { table, whereSql: clauses.join(" AND "), binds, includeLegacySnakeDefault };
}

function buildBucketFrom(spec: BucketFilterSpec): {
  cteSql: string;
  fromSql: string;
  whereSql: string;
  binds: unknown[];
} {
  const base = buildBucketWhere(spec);
  if (base.includeLegacySnakeDefault) {
    return {
      cteSql: `WITH dedup AS (
        SELECT account_id, high_score, play_count, total_coins, best_cleared, updated_at,
               ROW_NUMBER() OVER (
                 PARTITION BY account_id
                 ORDER BY high_score DESC, best_cleared DESC, updated_at ASC
               ) AS rn
        FROM ${base.table}
        WHERE ${base.whereSql}
      ) `,
      fromSql: `FROM dedup r INNER JOIN accounts a ON a.account_id = r.account_id`,
      whereSql: `r.rn = 1`,
      binds: base.binds,
    };
  }
  const aliased = buildBucketWhere(spec, "r");
  return {
    cteSql: "",
    fromSql: `FROM ${aliased.table} r INNER JOIN accounts a ON a.account_id = r.account_id`,
    whereSql: aliased.whereSql,
    binds: aliased.binds,
  };
}

async function countBucketPlayers(env: Env, spec: BucketFilterSpec): Promise<number> {
  const base = buildBucketWhere(spec);
  const countExpr = base.includeLegacySnakeDefault ? "COUNT(DISTINCT account_id)" : "COUNT(*)";
  const row = await env.DB.prepare(
    `SELECT ${countExpr} AS cnt FROM ${base.table} WHERE ${base.whereSql}`
  )
    .bind(...base.binds)
    .first<{ cnt: number }>();
  return row?.cnt ?? 0;
}

async function queryBucketEntries(
  env: Env,
  spec: BucketFilterSpec,
  limit: number
): Promise<GameBoardRow[]> {
  const src = buildBucketFrom(spec);
  const res = await env.DB.prepare(
    `${src.cteSql}SELECT a.public_id,
            COALESCE(a.nickname, 'RetroGeek') AS nickname,
            r.high_score,
            r.play_count,
            r.total_coins,
            r.best_cleared,
            r.updated_at
     ${src.fromSql}
     WHERE ${src.whereSql}
     ORDER BY r.high_score DESC, r.best_cleared DESC, r.updated_at ASC, a.public_id ASC
     LIMIT ?`
  )
    .bind(...src.binds, limit)
    .all<GameBoardRow>();
  return res.results ?? [];
}

async function queryBucketPlayerRow(
  env: Env,
  spec: BucketFilterSpec,
  publicIdUpper: string
): Promise<GameBoardRow | null> {
  const aliased = buildBucketWhere(spec, "r");
  return await env.DB.prepare(
    `SELECT a.public_id,
            COALESCE(a.nickname, 'RetroGeek') AS nickname,
            r.high_score,
            r.play_count,
            r.total_coins,
            r.best_cleared,
            r.updated_at
     FROM ${aliased.table} r
     INNER JOIN accounts a ON a.account_id = r.account_id
     WHERE ${aliased.whereSql} AND UPPER(a.public_id) = ?
     ORDER BY r.high_score DESC, r.best_cleared DESC, r.updated_at ASC
     LIMIT 1`
  )
    .bind(...aliased.binds, publicIdUpper)
    .first<GameBoardRow>();
}

async function countRankAhead(
  env: Env,
  spec: BucketFilterSpec,
  target: RankScoreTarget
): Promise<number> {
  const src = buildBucketFrom(spec);
  const rankRow = await env.DB.prepare(
    `${src.cteSql}SELECT COUNT(*) + 1 AS rank
     ${src.fromSql}
     WHERE ${src.whereSql}
       AND (r.high_score > ?
            OR (r.high_score = ? AND r.best_cleared > ?)
            OR (r.high_score = ? AND r.best_cleared = ? AND r.updated_at < ?)
            OR (r.high_score = ? AND r.best_cleared = ? AND r.updated_at = ? AND a.public_id < ?))`
  )
    .bind(
      ...src.binds,
      target.high_score,
      target.high_score,
      target.best_cleared,
      target.high_score,
      target.best_cleared,
      target.updated_at,
      target.high_score,
      target.best_cleared,
      target.updated_at,
      target.public_id
    )
    .first<{ rank: number }>();
  return rankRow?.rank ?? 1;
}

// ---------- Endpoint Handlers ----------

async function handleAccountLink(request: Request, env: Env): Promise<Response> {
  const authErr = checkApiKey(request, env);
  if (authErr) return authErr;

  const body = await parseJsonObject<AccountLinkPayload>(request);
  if (!body) {
    return jsonResponse({ ok: false, error: "invalid_json" }, 400);
  }

  const syncCode = extractSyncCode(request, body.sync_code);
  if (!isValidSyncCode(syncCode)) {
    return jsonResponse({ ok: false, error: "invalid_sync_code" }, 400);
  }

  const mode = typeof body.mode === "string" ? body.mode.trim().toLowerCase() : "ensure";
  if (mode !== "ensure" && mode !== "link") {
    return jsonResponse({ ok: false, error: "invalid_mode" }, 400);
  }

  const profileCheck = validateProfileJson(body.profile_json);
  if (!profileCheck.ok) {
    return jsonResponse({ ok: false, error: "invalid_profile_json" }, 400);
  }
  const profileUpdatedAt = toSafeUnixTs(body.profile_updated_at, 0);

  let account: AccountRow | null = null;
  if (mode === "link") {
    account = await findAccountBySyncCode(env, syncCode);
    if (!account) {
      return jsonResponse({ ok: false, error: "sync_code_not_found" }, 404);
    }
    await env.DB.prepare(
      `UPDATE accounts SET last_active_at = CURRENT_TIMESTAMP WHERE account_id = ?`
    )
      .bind(account.account_id)
      .run();
  } else {
    account = await ensureAccountBySyncCode(
      env,
      syncCode,
      body.device_id,
      body.nickname,
      profileCheck.value,
      profileUpdatedAt
    );
  }

  const week = getUtc8WeekInfo();

  const personalRes = await env.DB.prepare(
    `SELECT game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared
     FROM personal_records
     WHERE account_id = ?
     ORDER BY game_id ASC, map_size ASC, speed_tier ASC, accel_bps ASC
     LIMIT ?`
  )
    .bind(account.account_id, MAX_RETURNED_RECORDS)
    .all<PersonalRecordRow>();

  const weeklyRes = await env.DB.prepare(
    `SELECT week_id, game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared
     FROM weekly_records
     WHERE account_id = ? AND week_id = ?
     ORDER BY game_id ASC, map_size ASC, speed_tier ASC, accel_bps ASC
     LIMIT ?`
  )
    .bind(account.account_id, week.week_id, MAX_RETURNED_RECORDS)
    .all<WeeklyRecordRow>();

  const mergeLegacySnakeRows = <T extends PersonalRecordRow>(rows: T[]): T[] => {
    const byKey = new Map<string, T>();
    for (const row of rows) {
      const normMap = row.game_id === "snake" && row.map_size === "default" ? "medium" : row.map_size;
      const weekPart = "week_id" in row ? String((row as unknown as WeeklyRecordRow).week_id) : "";
      const key = `${weekPart}|${row.game_id}|${normMap}|${row.speed_tier}|${row.accel_bps}`;
      const existing = byKey.get(key);
      if (!existing) {
        byKey.set(key, { ...row, map_size: normMap });
      } else {
        existing.high_score = Math.max(existing.high_score, row.high_score);
        existing.play_count = Math.max(existing.play_count, row.play_count);
        existing.total_coins = Math.max(existing.total_coins, row.total_coins);
        existing.best_cleared = Math.max(existing.best_cleared, row.best_cleared);
      }
    }
    return Array.from(byKey.values());
  };

  return jsonResponse({
    ok: true,
    week_id: week.week_id,
    seconds_until_reset: week.seconds_until_reset,
    account: {
      account_id: account.account_id,
      public_id: account.public_id,
      nickname: account.nickname,
      profile_json: account.profile_json,
      profile_updated_at: account.profile_updated_at,
    },
    personal_records: mergeLegacySnakeRows(personalRes.results ?? []),
    weekly_records: mergeLegacySnakeRows(weeklyRes.results ?? []),
  });
}

async function handlePostProfile(request: Request, env: Env): Promise<Response> {
  const authErr = checkApiKey(request, env);
  if (authErr) return authErr;

  const body = await parseJsonObject<ProfilePayload>(request);
  if (!body) {
    return jsonResponse({ ok: false, error: "invalid_json" }, 400);
  }

  const syncCode = extractSyncCode(request, body.sync_code);
  if (!isValidSyncCode(syncCode)) {
    return jsonResponse({ ok: false, error: "invalid_sync_code" }, 400);
  }

  const profileCheck = validateProfileJson(body.profile_json);
  if (!profileCheck.ok) {
    return jsonResponse({ ok: false, error: "invalid_profile_json" }, 400);
  }

  const nickname = sanitizeNickname(body.nickname);
  const incomingTs = toSafeUnixTs(body.profile_updated_at, Math.floor(Date.now() / 1000));

  const account = await ensureAccountBySyncCode(
    env,
    syncCode,
    body.device_id,
    nickname,
    profileCheck.value,
    incomingTs
  );

  await env.DB.prepare(
    `UPDATE accounts
     SET nickname           = CASE WHEN ? >= profile_updated_at THEN ? ELSE nickname END,
         profile_json       = CASE WHEN ? >= profile_updated_at THEN ? ELSE profile_json END,
         profile_updated_at = CASE WHEN ? >= profile_updated_at THEN ? ELSE profile_updated_at END,
         last_active_at     = CURRENT_TIMESTAMP
     WHERE account_id = ?`
  )
    .bind(
      incomingTs,
      nickname,
      incomingTs,
      profileCheck.value,
      incomingTs,
      incomingTs,
      account.account_id
    )
    .run();

  const updated = (await findAccountByAccountId(env, account.account_id)) ?? account;
  return jsonResponse({
    ok: true,
    account: {
      account_id: updated.account_id,
      public_id: updated.public_id,
      nickname: updated.nickname,
      profile_json: updated.profile_json,
      profile_updated_at: updated.profile_updated_at,
    },
  });
}

async function handlePostScore(request: Request, env: Env): Promise<Response> {
  const authErr = checkApiKey(request, env);
  if (authErr) return authErr;

  const body = await parseJsonObject<ScorePayload>(request);
  if (!body) {
    return jsonResponse({ ok: false, error: "invalid_json" }, 400);
  }

  const gameId = typeof body.game_id === "string" ? body.game_id.trim().toLowerCase() : "";
  if (!VALID_GAME_SET.has(gameId)) {
    return jsonResponse(
      { ok: false, error: "invalid_game_id", allowed: Array.from(VALID_GAMES) },
      400
    );
  }

  const normalizedSync = extractSyncCode(request, body.sync_code);

  let account: AccountRow;
  if (normalizedSync.length > 0) {
    if (!isValidSyncCode(normalizedSync)) {
      return jsonResponse({ ok: false, error: "invalid_sync_code" }, 400);
    }
    account = await ensureAccountBySyncCode(
      env,
      normalizedSync,
      body.device_id,
      body.nickname
    );
    if (
      account.profile_updated_at === 0 &&
      typeof body.nickname === "string" &&
      body.nickname.trim().length > 0
    ) {
      const nick = sanitizeNickname(body.nickname);
      if (nick !== account.nickname) {
        await env.DB.prepare(
          `UPDATE accounts SET nickname = ?, last_active_at = CURRENT_TIMESTAMP WHERE account_id = ?`
        )
          .bind(nick, account.account_id)
          .run();
        account = { ...account, nickname: nick };
      }
    }
  } else {
    if (!isValidDeviceId(body.device_id)) {
      return jsonResponse({ ok: false, error: "invalid_device_id" }, 400);
    }
    account = await ensureLegacyAccountByDeviceId(env, body.device_id, body.nickname);
  }

  const std = standardParamKeyForGame(gameId);
  const paramKey = normalizeParamKey(
    gameId,
    body.map_size ?? std.map_size,
    body.speed_tier ?? std.speed_tier,
    body.accel_bps ?? std.accel_bps
  );

  const incomingHighScore = toSafeInt(body.high_score ?? body.score, 0, MAX_REASONABLE_SCORE);
  let highScore = incomingHighScore;
  let playCount = Math.max(1, toSafeInt(body.play_count, 1, MAX_REASONABLE_COINS));
  let totalCoins = toSafeInt(body.total_coins ?? body.coins, 0, MAX_REASONABLE_COINS);
  const bestCleared = toClearedFlag(gameId, body.best_cleared);
  const includeLegacySnakeDefault = gameId === "snake" && paramKey.map_size === "medium";

  // v1.4.1: Self-heal any legacy snake map_size='default' personal row atomically (only when present)
  let legacyPersonal: { high_score: number; play_count: number; total_coins: number; updated_at: string } | null = null;
  if (includeLegacySnakeDefault) {
    legacyPersonal = await env.DB.prepare(
      `SELECT high_score, play_count, total_coins, updated_at
       FROM personal_records
       WHERE account_id = ? AND game_id = 'snake' AND map_size = 'default'
         AND speed_tier = ? AND accel_bps = ?`
    )
      .bind(account.account_id, paramKey.speed_tier, paramKey.accel_bps)
      .first<{ high_score: number; play_count: number; total_coins: number; updated_at: string }>();
    if (legacyPersonal) {
      highScore = Math.max(highScore, legacyPersonal.high_score);
      playCount = Math.max(playCount, legacyPersonal.play_count);
      totalCoins = Math.max(totalCoins, legacyPersonal.total_coins);
    }
  }
  const preserveLegacyPersonalTs =
    legacyPersonal !== null && legacyPersonal.high_score > incomingHighScore ? legacyPersonal.updated_at : null;

  // 1. Lifetime personal_records MAX UPSERT (preserve updated_at tie-breaker unless PB or clear improved)
  const personalUpsertStmt = env.DB.prepare(
    `INSERT INTO personal_records
       (account_id, game_id, map_size, speed_tier, accel_bps,
        high_score, play_count, total_coins, best_cleared, updated_at)
     VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, COALESCE(?, CURRENT_TIMESTAMP))
     ON CONFLICT(account_id, game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
       high_score   = MAX(personal_records.high_score, excluded.high_score),
       play_count   = MAX(personal_records.play_count, excluded.play_count),
       total_coins  = MAX(personal_records.total_coins, excluded.total_coins),
       best_cleared = MAX(personal_records.best_cleared, excluded.best_cleared),
       updated_at   = CASE
                        WHEN excluded.high_score > personal_records.high_score
                          OR excluded.best_cleared > personal_records.best_cleared
                        THEN excluded.updated_at
                        ELSE personal_records.updated_at
                      END`
  ).bind(
    account.account_id,
    gameId,
    paramKey.map_size,
    paramKey.speed_tier,
    paramKey.accel_bps,
    highScore,
    playCount,
    totalCoins,
    bestCleared,
    preserveLegacyPersonalTs
  );

  if (legacyPersonal) {
    const deleteLegacyPersonalStmt = env.DB.prepare(
      `DELETE FROM personal_records
       WHERE account_id = ? AND game_id = 'snake' AND map_size = 'default'
         AND speed_tier = ? AND accel_bps = ?`
    ).bind(account.account_id, paramKey.speed_tier, paramKey.accel_bps);
    await env.DB.batch([personalUpsertStmt, deleteLegacyPersonalStmt]);
  } else {
    await personalUpsertStmt.run();
  }

  // 2. Weekly seasonal UPSERT (only when payload week_id is omitted or matches server UTC+8 week)
  const week = getUtc8WeekInfo();
  const payloadWeekId = typeof body.week_id === "string" ? body.week_id.trim() : "";
  const shouldUpdateWeekly =
    payloadWeekId.length === 0 || (WEEK_ID_RE.test(payloadWeekId) && payloadWeekId === week.week_id);

  if (shouldUpdateWeekly) {
    const incomingWeeklyHigh = toSafeInt(
      body.weekly_high_score ?? body.high_score ?? body.score,
      0,
      MAX_REASONABLE_SCORE
    );
    let weeklyHighScore = incomingWeeklyHigh;
    let weeklyPlayCount = Math.max(
      1,
      toSafeInt(body.weekly_play_count ?? body.play_count, 1, MAX_REASONABLE_COINS)
    );
    let weeklyCoins = toSafeInt(
      body.weekly_coins ?? body.total_coins ?? body.coins,
      0,
      MAX_REASONABLE_COINS
    );
    const weeklyCleared = toClearedFlag(gameId, body.weekly_cleared ?? body.best_cleared);

    let legacyWeekly: { high_score: number; play_count: number; total_coins: number; updated_at: string } | null = null;
    if (includeLegacySnakeDefault) {
      legacyWeekly = await env.DB.prepare(
        `SELECT high_score, play_count, total_coins, updated_at
         FROM weekly_records
         WHERE week_id = ? AND account_id = ? AND game_id = 'snake' AND map_size = 'default'
           AND speed_tier = ? AND accel_bps = ?`
      )
        .bind(week.week_id, account.account_id, paramKey.speed_tier, paramKey.accel_bps)
        .first<{ high_score: number; play_count: number; total_coins: number; updated_at: string }>();
      if (legacyWeekly) {
        weeklyHighScore = Math.max(weeklyHighScore, legacyWeekly.high_score);
        weeklyPlayCount = Math.max(weeklyPlayCount, legacyWeekly.play_count);
        weeklyCoins = Math.max(weeklyCoins, legacyWeekly.total_coins);
      }
    }
    const preserveLegacyWeeklyTs =
      legacyWeekly !== null && legacyWeekly.high_score > incomingWeeklyHigh ? legacyWeekly.updated_at : null;

    const weeklyUpsertStmt = env.DB.prepare(
      `INSERT INTO weekly_records
         (week_id, account_id, game_id, map_size, speed_tier, accel_bps,
          high_score, play_count, total_coins, best_cleared, updated_at)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, COALESCE(?, CURRENT_TIMESTAMP))
       ON CONFLICT(week_id, account_id, game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
         high_score   = MAX(weekly_records.high_score, excluded.high_score),
         play_count   = MAX(weekly_records.play_count, excluded.play_count),
         total_coins  = MAX(weekly_records.total_coins, excluded.total_coins),
         best_cleared = MAX(weekly_records.best_cleared, excluded.best_cleared),
         updated_at   = CASE
                          WHEN excluded.high_score > weekly_records.high_score
                            OR excluded.best_cleared > weekly_records.best_cleared
                          THEN excluded.updated_at
                          ELSE weekly_records.updated_at
                        END`
    ).bind(
      week.week_id,
      account.account_id,
      gameId,
      paramKey.map_size,
      paramKey.speed_tier,
      paramKey.accel_bps,
      weeklyHighScore,
      weeklyPlayCount,
      weeklyCoins,
      weeklyCleared,
      preserveLegacyWeeklyTs
    );

    if (legacyWeekly) {
      const deleteLegacyWeeklyStmt = env.DB.prepare(
        `DELETE FROM weekly_records
         WHERE week_id = ? AND account_id = ? AND game_id = 'snake' AND map_size = 'default'
           AND speed_tier = ? AND accel_bps = ?`
      ).bind(week.week_id, account.account_id, paramKey.speed_tier, paramKey.accel_bps);
      await env.DB.batch([weeklyUpsertStmt, deleteLegacyWeeklyStmt]);
    } else {
      await weeklyUpsertStmt.run();
    }
  }

  // 3. Read back canonical lifetime & weekly rows + weekly rank
  const savedPersonal = await env.DB.prepare(
    `SELECT high_score, play_count, total_coins, best_cleared, updated_at
     FROM personal_records
     WHERE account_id = ? AND game_id = ? AND map_size = ? AND speed_tier = ? AND accel_bps = ?`
  )
    .bind(account.account_id, gameId, paramKey.map_size, paramKey.speed_tier, paramKey.accel_bps)
    .first<{
      high_score: number;
      play_count: number;
      total_coins: number;
      best_cleared: number;
      updated_at: string;
    }>();

  const savedWeekly = await env.DB.prepare(
    `SELECT high_score, play_count, total_coins, best_cleared, updated_at
     FROM weekly_records
     WHERE week_id = ? AND account_id = ? AND game_id = ?
       AND map_size = ? AND speed_tier = ? AND accel_bps = ?`
  )
    .bind(
      week.week_id,
      account.account_id,
      gameId,
      paramKey.map_size,
      paramKey.speed_tier,
      paramKey.accel_bps
    )
    .first<{
      high_score: number;
      play_count: number;
      total_coins: number;
      best_cleared: number;
      updated_at: string;
    }>();

  let rank = 0;
  if (savedWeekly) {
    rank = await countRankAhead(
      env,
      { scope: "weekly", weekId: week.week_id, gameId, paramKey },
      { ...savedWeekly, public_id: account.public_id }
    );
  } else if (savedPersonal) {
    rank = await countRankAhead(
      env,
      { scope: "alltime", weekId: week.week_id, gameId, paramKey },
      { ...savedPersonal, public_id: account.public_id }
    );
  }

  return jsonResponse({
    ok: true,
    week_id: week.week_id,
    game_id: gameId,
    device_id: account.account_id,
    public_id: account.public_id,
    nickname: account.nickname,
    map_size: paramKey.map_size,
    speed_tier: paramKey.speed_tier,
    accel_bps: paramKey.accel_bps,
    high_score: savedPersonal?.high_score ?? highScore,
    play_count: savedPersonal?.play_count ?? playCount,
    total_coins: savedPersonal?.total_coins ?? totalCoins,
    best_cleared: savedPersonal?.best_cleared ?? bestCleared,
    weekly_high_score: savedWeekly?.high_score ?? 0,
    rank,
    updated_at: savedPersonal?.updated_at ?? new Date().toISOString(),
  });
}

async function handleGetOverallLeaderboard(url: URL, env: Env): Promise<Response> {
  const scopeRaw = (url.searchParams.get("scope") ?? "weekly").trim().toLowerCase();
  const scope: LeaderboardScope = scopeRaw === "alltime" ? "alltime" : "weekly";
  const limitRaw = Number.parseInt(url.searchParams.get("limit") ?? "15", 10);
  const limit = Number.isFinite(limitRaw) ? Math.min(Math.max(limitRaw, 1), 50) : 15;
  const publicIdFilter = (url.searchParams.get("public_id") ?? "").trim().toUpperCase();

  const week = getUtc8WeekInfo();

  const standardClause = `(
    (r.game_id = 'dino' AND r.map_size = 'medium' AND r.speed_tier = 'medium' AND r.accel_bps = 100) OR
    (r.game_id = 'snake' AND r.map_size IN ('medium', 'default') AND r.speed_tier = 'medium' AND r.accel_bps = 100) OR
    (r.game_id IN ('tetris', 'mario') AND r.map_size = 'default' AND r.speed_tier = 'medium' AND r.accel_bps = 100)
  )`;

  const rowsRes =
    scope === "weekly"
      ? await env.DB.prepare(
          `SELECT r.account_id,
                  a.public_id,
                  COALESCE(a.nickname, 'RetroGeek') AS nickname,
                  r.game_id,
                  r.high_score,
                  r.play_count,
                  r.total_coins,
                  r.updated_at
           FROM weekly_records r
           INNER JOIN accounts a ON a.account_id = r.account_id
           WHERE r.week_id = ? AND ${standardClause}`
        )
          .bind(week.week_id)
          .all<OverallQueryRow>()
      : await env.DB.prepare(
          `SELECT r.account_id,
                  a.public_id,
                  COALESCE(a.nickname, 'RetroGeek') AS nickname,
                  r.game_id,
                  r.high_score,
                  r.play_count,
                  r.total_coins,
                  r.updated_at
           FROM personal_records r
           INNER JOIN accounts a ON a.account_id = r.account_id
           WHERE ${standardClause}`
        ).all<OverallQueryRow>();

  const rows = rowsRes.results ?? [];

  const top1: Record<GameId, number> = { dino: 0, snake: 0, tetris: 0, mario: 0 };
  interface PlayerAgg {
    public_id: string;
    nickname: string;
    dino_score: number;
    snake_score: number;
    tetris_score: number;
    mario_score: number;
    coins_by_game: Record<GameId, number>;
    plays_by_game: Record<GameId, number>;
    updated_at: string;
  }
  const byAccount = new Map<string, PlayerAgg>();

  for (const row of rows) {
    if (!VALID_GAME_SET.has(row.game_id)) continue;
    const g = row.game_id as GameId;
    if (row.high_score > top1[g]) {
      top1[g] = row.high_score;
    }

    let agg = byAccount.get(row.account_id);
    if (!agg) {
      agg = {
        public_id: row.public_id,
        nickname: row.nickname,
        dino_score: 0,
        snake_score: 0,
        tetris_score: 0,
        mario_score: 0,
        coins_by_game: { dino: 0, snake: 0, tetris: 0, mario: 0 },
        plays_by_game: { dino: 0, snake: 0, tetris: 0, mario: 0 },
        updated_at: row.updated_at || "",
      };
      byAccount.set(row.account_id, agg);
    }

    if (g === "dino") agg.dino_score = Math.max(agg.dino_score, row.high_score);
    else if (g === "snake") agg.snake_score = Math.max(agg.snake_score, row.high_score);
    else if (g === "tetris") agg.tetris_score = Math.max(agg.tetris_score, row.high_score);
    else if (g === "mario") agg.mario_score = Math.max(agg.mario_score, row.high_score);

    agg.coins_by_game[g] = Math.max(agg.coins_by_game[g], row.total_coins);
    agg.plays_by_game[g] = Math.max(agg.plays_by_game[g], row.play_count);
    if (row.updated_at && (!agg.updated_at || row.updated_at > agg.updated_at)) {
      agg.updated_at = row.updated_at;
    }
  }

  const calcNorm = (score: number, ref: number): number => {
    if (ref <= 0 || score <= 0) return 0;
    return Math.min(1000, Math.max(0, Math.round((1000 * score) / ref)));
  };

  const scored = Array.from(byAccount.values()).map((agg) => {
    const dinoNorm = calcNorm(agg.dino_score, top1.dino);
    const snakeNorm = calcNorm(agg.snake_score, top1.snake);
    const tetrisNorm = calcNorm(agg.tetris_score, top1.tetris);
    const marioNorm = calcNorm(agg.mario_score, top1.mario);
    const rawNormSum = dinoNorm + snakeNorm + tetrisNorm + marioNorm;
    const overallScore = Math.round(rawNormSum * 0.25);
    const totalCoins =
      agg.coins_by_game.dino + agg.coins_by_game.snake + agg.coins_by_game.tetris + agg.coins_by_game.mario;
    const totalPlays =
      agg.plays_by_game.dino + agg.plays_by_game.snake + agg.plays_by_game.tetris + agg.plays_by_game.mario;

    return {
      public_id: agg.public_id,
      nickname: agg.nickname,
      overall_score: overallScore,
      raw_norm_sum: rawNormSum,
      dino_score: agg.dino_score,
      snake_score: agg.snake_score,
      tetris_score: agg.tetris_score,
      mario_score: agg.mario_score,
      dino_norm: dinoNorm,
      snake_norm: snakeNorm,
      tetris_norm: tetrisNorm,
      mario_norm: marioNorm,
      total_coins: totalCoins,
      total_plays: totalPlays,
      updated_at: agg.updated_at,
    };
  });

  scored.sort((a, b) => {
    if (b.overall_score !== a.overall_score) return b.overall_score - a.overall_score;
    if (b.raw_norm_sum !== a.raw_norm_sum) return b.raw_norm_sum - a.raw_norm_sum;
    if (b.total_coins !== a.total_coins) return b.total_coins - a.total_coins;
    if (a.updated_at !== b.updated_at) return a.updated_at < b.updated_at ? -1 : 1;
    return a.public_id < b.public_id ? -1 : a.public_id > b.public_id ? 1 : 0;
  });

  const ranked = scored.map((item, idx) => ({
    rank: idx + 1,
    public_id: item.public_id,
    nickname: item.nickname,
    overall_score: item.overall_score,
    dino_score: item.dino_score,
    snake_score: item.snake_score,
    tetris_score: item.tetris_score,
    mario_score: item.mario_score,
    dino_norm: item.dino_norm,
    snake_norm: item.snake_norm,
    tetris_norm: item.tetris_norm,
    mario_norm: item.mario_norm,
    total_coins: item.total_coins,
    total_plays: item.total_plays,
  }));

  const entries = ranked.slice(0, limit);
  const myEntry = publicIdFilter
    ? ranked.find((entry) => entry.public_id.toUpperCase() === publicIdFilter) ?? null
    : null;

  return jsonResponse({
    ok: true,
    scope,
    week_id: week.week_id,
    seconds_until_reset: week.seconds_until_reset,
    top1_refs: top1,
    total_players: ranked.length,
    entries,
    my_entry: myEntry,
  });
}

async function handleGetGameLeaderboard(url: URL, env: Env): Promise<Response> {
  const gameId = (url.searchParams.get("game") ?? "").trim().toLowerCase();
  if (!VALID_GAME_SET.has(gameId)) {
    return jsonResponse(
      { ok: false, error: "invalid_game_id", allowed: Array.from(VALID_GAMES) },
      400
    );
  }

  const scopeRaw = (url.searchParams.get("scope") ?? "weekly").trim().toLowerCase();
  const scope: LeaderboardScope = scopeRaw === "alltime" ? "alltime" : "weekly";
  const limitRaw = Number.parseInt(url.searchParams.get("limit") ?? "15", 10);
  const limit = Number.isFinite(limitRaw) ? Math.min(Math.max(limitRaw, 1), 50) : 15;
  const publicIdFilter = (url.searchParams.get("public_id") ?? "").trim().toUpperCase();

  const std = standardParamKeyForGame(gameId);
  const paramKey = normalizeParamKey(
    gameId,
    url.searchParams.get("map") ?? std.map_size,
    url.searchParams.get("speed") ?? std.speed_tier,
    url.searchParams.get("accel") ?? std.accel_bps
  );
  const isStandard = isStandardRankedConfig(gameId, paramKey);
  const week = getUtc8WeekInfo();
  const bucketSpec: BucketFilterSpec = { scope, weekId: week.week_id, gameId, paramKey };

  const totalPlayers = await countBucketPlayers(env, bucketSpec);
  const boardRows = await queryBucketEntries(env, bucketSpec, limit);

  const entries = boardRows.map((row, idx) => ({
    rank: idx + 1,
    public_id: row.public_id,
    nickname: row.nickname,
    high_score: row.high_score,
    play_count: row.play_count,
    total_coins: row.total_coins,
    best_cleared: row.best_cleared,
    updated_at: row.updated_at,
  }));

  let myEntry: (typeof entries)[number] | null = null;
  if (publicIdFilter) {
    const inTop = entries.find((e) => e.public_id.toUpperCase() === publicIdFilter);
    if (inTop) {
      myEntry = inTop;
    } else {
      const meRow = await queryBucketPlayerRow(env, bucketSpec, publicIdFilter);
      if (meRow) {
        const myRank = await countRankAhead(env, bucketSpec, meRow);
        myEntry = {
          rank: myRank,
          public_id: meRow.public_id,
          nickname: meRow.nickname,
          high_score: meRow.high_score,
          play_count: meRow.play_count,
          total_coins: meRow.total_coins,
          best_cleared: meRow.best_cleared,
          updated_at: meRow.updated_at,
        };
      }
    }
  }

  return jsonResponse({
    ok: true,
    game: gameId,
    scope,
    week_id: week.week_id,
    seconds_until_reset: week.seconds_until_reset,
    map_size: paramKey.map_size,
    speed_tier: paramKey.speed_tier,
    accel_bps: paramKey.accel_bps,
    is_standard: isStandard,
    total_players: totalPlayers || entries.length,
    entries,
    my_entry: myEntry,
  });
}

async function queryLegacyGameLeaderboard(
  env: Env,
  gameId: string,
  limit: number
): Promise<Array<LegacyBoardRow & { rank: number }>> {
  const std = standardParamKeyForGame(gameId);
  const src = buildBucketFrom({ scope: "alltime", weekId: "", gameId, paramKey: std });
  const result = await env.DB.prepare(
    `${src.cteSql}SELECT r.account_id AS device_id,
            a.public_id,
            COALESCE(a.nickname, 'RetroGeek') AS nickname,
            r.high_score,
            r.play_count,
            r.total_coins,
            r.updated_at
     ${src.fromSql}
     WHERE ${src.whereSql}
     ORDER BY r.high_score DESC, r.updated_at ASC
     LIMIT ?`
  )
    .bind(...src.binds, limit)
    .all<LegacyBoardRow>();

  return (result.results ?? []).map((row, idx) => ({
    rank: idx + 1,
    ...row,
  }));
}

async function handleLegacyGetLeaderboard(url: URL, env: Env): Promise<Response> {
  const gameParam = (url.searchParams.get("game") ?? "").trim().toLowerCase();
  const limitRaw = Number.parseInt(url.searchParams.get("limit") ?? "10", 10);
  const limit = Number.isFinite(limitRaw) ? Math.min(Math.max(limitRaw, 1), 50) : 10;

  if (!gameParam || gameParam === "all") {
    const games: Record<string, Array<LegacyBoardRow & { rank: number }>> = {};
    for (const g of VALID_GAMES) {
      games[g] = await queryLegacyGameLeaderboard(env, g, limit);
    }
    return jsonResponse({ ok: true, game: "all", limit, games });
  }

  if (!VALID_GAME_SET.has(gameParam)) {
    return jsonResponse(
      { ok: false, error: "invalid_game_id", allowed: Array.from(VALID_GAMES) },
      400
    );
  }

  const entries = await queryLegacyGameLeaderboard(env, gameParam, limit);
  return jsonResponse({ ok: true, game: gameParam, limit, entries });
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
        const week = getUtc8WeekInfo();
        return jsonResponse({
          ok: true,
          service: "retro-arcade-cloud",
          version: "1.4.1",
          week_id: week.week_id,
          seconds_until_reset: week.seconds_until_reset,
          server_time: week.server_time,
          endpoints: [
            "GET /api/health",
            "POST /api/account/link",
            "POST /api/profile",
            "POST /api/score",
            "GET /api/leaderboard/overall?scope=weekly|alltime",
            "GET /api/leaderboard/game?game=dino&scope=weekly|alltime",
            "GET /api/leaderboard?game=dino",
          ],
        });
      }

      if (request.method === "POST" && path === "/api/account/link") {
        return await handleAccountLink(request, env);
      }

      if (request.method === "POST" && path === "/api/profile") {
        return await handlePostProfile(request, env);
      }

      if (request.method === "POST" && path === "/api/score") {
        return await handlePostScore(request, env);
      }

      if (request.method === "GET" && path === "/api/leaderboard/overall") {
        return await handleGetOverallLeaderboard(url, env);
      }

      if (request.method === "GET" && path === "/api/leaderboard/game") {
        return await handleGetGameLeaderboard(url, env);
      }

      if (request.method === "GET" && path === "/api/leaderboard") {
        return await handleLegacyGetLeaderboard(url, env);
      }

      return jsonResponse({ ok: false, error: "not_found", path }, 404);
    } catch (err) {
      console.error("Worker unhandled error:", err);
      return jsonResponse({ ok: false, error: "internal_error" }, 500);
    }
  },
};
