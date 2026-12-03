// Profiles that crash at load with "indirect call to 00000000" in sub_827C5FD8 (GitHub #9, 2026-12-02), and reward cars
// that turn out to be another car (GitHub #5: a Brera that shows and drives as a Fiesta).
//
// sub_827C5FD8 builds a car's physics. r5 points to the car's saved setup: +0 the car's Ordinal (Data_Car Id), +4 its
// installed upgrade parts (42 words, slot 0 = List_UpgradeEngine, Id = Ordinal * 1000 + level), +348 a flag that
// makes the game take the car's stock parts from the database instead (sub_827C4548). For each part it calls a
// Create...UpgradeRecord function (sub_827BCD50 for the car's parts), which gives back no record when the part isn't
// that car's ("ERROR: CreateCarPartUpgradeRecord: Ordinal doesn't match part's"), and the caller then calls through
// the null record. #9's profile has a Nissan Versa (1209) whose parts are all a Ford Focus RS's (1086000): saved
// while the recompiled memset damaged the game database (fixed in 0.45, GitHub #5/#6).
//
// A car whose engine slot holds another car's part gets its stock parts written into its setup (the game's own stock
// list, sub_827C4548) before it is built, so the profile loads and the car is the car it says it is; the upgrades
// it had are gone (they were another car's anyway). Logged once per car. FM3_NO_PART_FALLBACK=1 = as the game.
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <mutex>
#include <set>

#include "kernel/imports.h"
#include "kernel/thread.h"
#include "live_switch.h"
#include "log.h"

PPC_FUNC_IMPL(__imp__sub_827C5FD8);
PPC_EXTERN_FUNC(sub_827FD148);
PPC_EXTERN_FUNC(sub_827C4548);
PPC_FUNC(sub_827C5FD8)
{
    void SqlRememberConnection(uint32_t);
    if (ctx.r4.u32)
        SqlRememberConnection(PPC_LOAD_U32(ctx.r4.u32));
    static LiveSwitch off("FM3_NO_PART_FALLBACK");
    const uint32_t setup = ctx.r5.u32;
    const uint32_t ordinal = setup ? PPC_LOAD_U32(setup) : 0;
    const int32_t engine = setup ? int32_t(PPC_LOAD_U32(setup + 4)) : -1;
    const bool stockFlag = setup && PPC_LOAD_U8(setup + 348) != 0;
    const bool foreign = !off && ordinal && !stockFlag && engine >= 0 && uint32_t(engine) / 1000 != ordinal;
    if (!foreign)
    {
        __imp__sub_827C5FD8(ctx, base);
        return;
    }
    static std::mutex lock;
    static std::set<uint32_t> logged;
    {
        std::lock_guard<std::mutex> g(lock);
        if (logged.insert(ordinal).second)
            Log("part records: car %u has another car's parts (engine part %d, car %d): given its stock parts", ordinal, engine,
                engine / 1000);
    }
    // The car's stock parts from the game (sub_827C4548: r3 = 42-word list, r4 = a reference to the database connection,
    // which it releases, r5 = Ordinal), into the car's setup itself: later readers (performance index, garage, upgrade
    // shop) then see the same parts, and the profile saves the repaired car.
    const PPCContext in = ctx;
    const uint32_t frame = (in.r1.u32 - 1024) & ~15u; // scratch below the caller's frame
    const uint32_t ref = frame + 512, list = frame + 576;
    ctx.r1.u64 = frame;
    ctx.r3.u64 = ref;
    ctx.r4.u64 = in.r4.u32;
    ctx.lr = 0x827C5FD8;
    sub_827FD148(ctx, base); // copies (and AddRefs) the caller's connection reference
    ctx.r1.u64 = frame;
    ctx.r3.u64 = list;
    ctx.r4.u64 = ref;
    ctx.r5.u64 = ordinal;
    ctx.lr = 0x827C5FD8;
    sub_827C4548(ctx, base);
    const uint32_t stockEngine = PPC_LOAD_U32(list);
    if (stockEngine / 1000 == ordinal)
        for (uint32_t i = 0; i < 42; i++)
            PPC_STORE_U32(setup + 4 + 4 * i, PPC_LOAD_U32(list + 4 * i));
    else
        Log("part records: car %u: the stock parts didn't come back (engine %d); left as saved", ordinal, int32_t(stockEngine));
    ctx = in;
    __imp__sub_827C5FD8(ctx, base);
}

// Other readers of a car's parts (the garage car's performance figures, sub_8230F638, has its own copy of the setup)
// call CreateCarPartUpgradeRecord directly (r3 = result handle, r4 = a reference to the database connection, which
// it releases, r5 = slot, r6 = the car's Ordinal, r7 = the part's Id): a part that gives no record there is asked for
// again as that car's stock part for the slot (Id = Ordinal * 1000, the table's IsStock row).
PPC_FUNC_IMPL(__imp__sub_827BCD50);
PPC_FUNC(sub_827BCD50)
{
    const PPCContext in = ctx;
    __imp__sub_827BCD50(ctx, base);
    const uint32_t handle = in.r3.u32, slot = in.r5.u32, ordinal = in.r6.u32, part = in.r7.u32, stock = ordinal * 1000;
    static LiveSwitch off("FM3_NO_PART_FALLBACK");
    if (PPC_LOAD_U32(handle) != 0 || off || part == stock || ordinal == 0 || ordinal > 4000000)
        return;
    const uint32_t conn = PPC_LOAD_U32(in.r4.u32);
    if (!conn)
        return;
    // Another reference for the second call (the first one released the caller's): sub_827FD148 copies one.
    const uint32_t frame = (in.r1.u32 - 1024) & ~15u, ref = frame + 512;
    ctx = in;
    ctx.r1.u64 = frame;
    ctx.r3.u64 = ref;
    ctx.r4.u64 = in.r4.u32;
    ctx.lr = 0x827BCD50;
    sub_827FD148(ctx, base);
    ctx = in;
    ctx.r1.u64 = frame;
    ctx.r4.u64 = ref;
    ctx.r7.u64 = stock;
    __imp__sub_827BCD50(ctx, base);
    const bool ok = PPC_LOAD_U32(handle) != 0;
    ctx.r1.u64 = in.r1.u64;
    static std::mutex lock;
    static std::set<uint64_t> logged;
    std::lock_guard<std::mutex> g(lock);
    if (logged.insert((uint64_t(ordinal) << 32) | slot).second)
        Log("part records: car %u slot %u: part %d isn't this car's; %s", ordinal, slot, int32_t(part),
            ok ? "using its stock part" : "its stock part gives no record either");
}

// Debug (2026-12-03, GitHub #10): FM3_SQL=<query> (live, `Fm3 "env FM3_SQL ..."`) runs that query once on the game's
// database connection (the one the last car build used, with the profile attached as Profile0) at the next main frame
// and logs the first row's column `v` (so: SELECT group_concat(...) AS v ...). Up to 4000 characters of query.
namespace
{
std::atomic<uint32_t> g_sqlConn{ 0 };
std::string ReadGuestString(uint32_t s) // a guest MSVC std::string: text inline at +4 below 16 capacity, size at +20
{
    const uint32_t size = LoadBE32(s + 20), cap = LoadBE32(s + 24);
    if (size > 1u << 20)
        return "<bad size>";
    const uint32_t text = cap < 16 ? s + 4 : LoadBE32(s + 4);
    return std::string(GuestPtr<char>(text), size);
}
} // namespace

void SqlRememberConnection(uint32_t conn)
{
    if (conn)
        g_sqlConn.store(conn, std::memory_order_relaxed);
}

// Runs `sql` on `conn` (conn->vtable[52], the game's own query; text up to 4000 characters) and returns the first row's
// column `v`; `rows` = the row count, -1 if the query failed. The guest registers are as before afterwards.
std::string RunSql(PPCContext& ctx, uint32_t conn, const std::string& query, int32_t& rows)
{
    rows = -1;
    if (!conn)
        return "<no connection>";
    const PPCContext saved = ctx;
    const std::string sql = query.substr(0, 4000);
    const uint32_t sp = ctx.r1.u32;
    const uint32_t text = (sp - 4096 - 256) & ~15u, column = text - 64, slot = column - 16;
    memcpy(GuestPtr<char>(text), sql.c_str(), sql.size() + 1);
    StoreBE32(slot, 0);
    ctx.r1.u64 = (slot - 256) & ~15u;
    ctx.r3.u64 = slot;
    ctx.r4.u64 = conn;
    ctx.r5.u64 = text;
    GuestCall(ctx, LoadBE32(LoadBE32(conn) + 52));
    const uint32_t result = LoadBE32(slot);
    std::string value = "<query failed>";
    if (result)
    {
        ctx.r1.u64 = (slot - 256) & ~15u;
        ctx.r3.u64 = result;
        GuestCall(ctx, LoadBE32(LoadBE32(result) + 144));
        rows = ctx.r3.s32;
        value = "";
        if (rows > 0)
        {
            memset(GuestPtr<char>(column), 0, 28);
            GuestPtr<char>(column)[4] = 'v';
            StoreBE32(column + 20, 1);
            StoreBE32(column + 24, 15);
            ctx.r1.u64 = (slot - 256) & ~15u;
            ctx.r3.u64 = result;
            ctx.r4.u64 = column;
            GuestCall(ctx, LoadBE32(LoadBE32(result) + 108));
            if (ctx.r3.u32)
                value = ReadGuestString(ctx.r3.u32);
        }
        ctx.r1.u64 = (slot - 256) & ~15u;
        ctx.r3.u64 = result;
        GuestCall(ctx, LoadBE32(LoadBE32(result) + 8));
    }
    ctx = saved;
    return value;
}

void SqlDebugFrame(PPCContext& ctx)
{
    static std::string last;
    const char* q = getenv("FM3_SQL");
    if (!q || !*q || last == q)
        return;
    last = q;
    const uint32_t conn = g_sqlConn.load(std::memory_order_relaxed);
    if (!conn)
    {
        Log("sql: no database connection seen yet (load a profile first)");
        return;
    }
    int32_t rows = -1;
    const std::string value = RunSql(ctx, conn, q, rows);
    Log("sql: %d rows: %.4000s", rows, q);
    for (size_t i = 0; i < value.size(); i += 900)
        Log("sql:   %s", value.substr(i, 900).c_str());
}

// GitHub #10 (2026-12-03): cars bought on a damaged profile overwrite each other. The game gives a new car the first free
// garage Id (sub_8227E2F0: "SELECT Id FROM <garage> ORDER BY Id ASC", the first row whose Id is above its 1-based
// position). A row whose fields are all NULL (left by the recompiled memset bug before 0.45, which zeroed record
// headers) sorts first and reads as a large number, so every new car got Id 1, and saving any of them (UPDATE ... WHERE
// Id = 1) wrote its parts into all of them. Two repairs:
// (1) after the profile's tables are copied in (sub_8277E1A8, "INSERT INTO [%s%s] SELECT * FROM filedb.[%s]"), garage
//     rows without an Id are deleted and each later row sharing an Id gets the next free one (max + 1). The profile
//     keeps them at its next save. A repaired car keeps its own car; its parts were another car's, so the part repair
//     above gives it its stock parts.
// (2) the free Id the game picks is checked: one that a row already has is replaced by max + 1.
// FM3_NO_GARAGE_REPAIR=1 = as the game.
namespace
{
constexpr uint32_t kDbConnection = 0x82C2290C; // the game's database (with the profile tables), as sub_8227E2F0 reads it

std::string Sql(PPCContext& ctx, const std::string& query, int32_t& rows)
{
    return RunSql(ctx, LoadBE32(kDbConnection), query, rows);
}

void RepairGarage(PPCContext& ctx, const std::string& table)
{
    int32_t rows = -1;
    const std::string nulls = Sql(ctx, "SELECT count(*) AS v FROM " + table + " WHERE Id IS NULL", rows);
    if (rows < 0)
        return;
    int deleted = 0, renumbered = 0;
    if (nulls != "0" && !nulls.empty())
    {
        Sql(ctx, "DELETE FROM " + table + " WHERE Id IS NULL", rows);
        deleted = atoi(nulls.c_str());
    }
    for (int i = 0; i < 600; i++)
    {
        const std::string dup = Sql(ctx, "SELECT a.rowid AS v FROM " + table + " AS a WHERE EXISTS (SELECT 1 FROM " + table +
                " AS b WHERE b.Id = a.Id AND b.rowid < a.rowid) LIMIT 1", rows);
        if (rows <= 0 || dup.empty())
            break;
        const std::string from = Sql(ctx, "SELECT Id || ' car ' || ifnull(CarId, '?') AS v FROM " + table + " WHERE rowid = " + dup, rows);
        const std::string to = Sql(ctx, "SELECT max(Id) + 1 AS v FROM " + table, rows);
        Sql(ctx, "UPDATE " + table + " SET Id = " + to + " WHERE rowid = " + dup, rows);
        Log("garage repair: %s row %s (Id %s) shared its Id with an earlier car: now Id %s", table.c_str(), dup.c_str(), from.c_str(), to.c_str());
        renumbered++;
    }
    if (deleted || renumbered)
        Log("garage repair: %s: %d empty row(s) deleted, %d car(s) given their own Id", table.c_str(), deleted, renumbered);
}
} // namespace

// The profile's tables copied from its file into the game's database.
PPC_FUNC_IMPL(__imp__sub_8277E1A8);
PPC_FUNC(sub_8277E1A8)
{
    __imp__sub_8277E1A8(ctx, base);
    static LiveSwitch off("FM3_NO_GARAGE_REPAIR");
    if (off || !LoadBE32(kDbConnection))
        return;
    const PPCContext saved = ctx;
    for (int p = 0; p < 4; p++)
    {
        int32_t rows = -1;
        const std::string table = "Profile" + std::to_string(p) + "_Career_Garage";
        Sql(ctx, "SELECT 1 AS v FROM sqlite_master WHERE name = '" + table + "'", rows);
        if (rows > 0)
            RepairGarage(ctx, table);
    }
    ctx = saved;
}

// The free garage Id for a new car (r3 = the garage, its table name a std::string at +4; returns the Id, 0 = full).
PPC_FUNC_IMPL(__imp__sub_8227E2F0);
PPC_FUNC(sub_8227E2F0)
{
    const uint32_t garage = ctx.r3.u32;
    __imp__sub_8227E2F0(ctx, base);
    static LiveSwitch off("FM3_NO_GARAGE_REPAIR");
    const uint32_t id = ctx.r3.u32;
    if (off || !id || !garage)
        return;
    const PPCContext saved = ctx;
    const std::string table = ReadGuestString(garage + 4);
    int32_t rows = -1;
    const std::string taken = Sql(ctx, "SELECT count(*) AS v FROM " + table + " WHERE Id = " + std::to_string(id), rows);
    uint32_t fixed = id;
    if (rows > 0 && taken != "0" && !taken.empty())
    {
        const std::string next = Sql(ctx, "SELECT ifnull(max(Id), 0) + 1 AS v FROM " + table, rows);
        fixed = uint32_t(strtoul(next.c_str(), nullptr, 10));
        Log("garage repair: the new car's garage Id %u is taken in %s: Id %u instead", id, table.c_str(), fixed);
    }
    ctx = saved;
    if (fixed)
        ctx.r3.u64 = fixed;
}

// Content packs whose database merges overlap (2026-12-03): a pack's media/db/patch/<n>_merge.slt is merged into the
// game's database table by table (sub_8277BB18, vtable[9] of the connection: "INSERT INTO <t> SELECT * FROM filedb.<t>
// EXCEPT SELECT * FROM <t>"), one statement per table. Identical rows are skipped, but a row whose key an earlier pack
// already added with other values fails the whole statement, so the table's new rows are lost with it: the Stig's
// Garage and Forza Ultimate Car Pack re-adds 7 cars of Disc 2's Forza Ultimate Car Pack 3 (with small differences),
// and the Mercedes SLS AMG, Lexus LFA and Koenigsegg CCX never reached Data_Car (or most other tables). These
// statements run as INSERT OR IGNORE instead: the same when nothing clashes; on a clash the earlier pack's rows stay as
// they are and only the missing rows are added (logged). The statement's result object is returned either way, so the
// failure can't be seen from it. Profile tables (Profile<n>_...) are left alone. FM3_NO_MERGE_FIX=1 = as the game.
PPC_FUNC_IMPL(__imp__sub_8277FA90);
PPC_FUNC(sub_8277FA90) // the connection's vtable[13]: r3 = result out, r4 = connection, r5 = the SQL text
{
    static LiveSwitch off("FM3_NO_MERGE_FIX");
    static const char kHead[] = "INSERT INTO ", kFrom[] = " SELECT * FROM filedb.";
    const char* sql = ctx.r5.u32 ? GuestPtr<char>(ctx.r5.u32) : "";
    const char* table = sql + sizeof(kHead) - 1;
    if (off || !ctx.r3.u32 || strncmp(sql, kHead, sizeof(kHead) - 1) || !strstr(sql, kFrom) || !strncmp(table, "Profile", 7) ||
        !strncmp(table, "[Profile", 8) || strlen(sql) > 900)
    {
        __imp__sub_8277FA90(ctx, base);
        return;
    }
    const std::string name(table, strcspn(table, " "));
    const std::string retry = std::string("INSERT OR IGNORE INTO ") + table;
    const uint32_t sp = ctx.r1.u32, conn = ctx.r4.u32;
    const uint32_t copy = (sp - 4096 - 1024) & ~15u;
    memcpy(GuestPtr<char>(copy), retry.c_str(), retry.size() + 1);
    ctx.r1.u64 = (copy - 256) & ~15u;
    ctx.r5.u64 = copy;
    __imp__sub_8277FA90(ctx, base);
    ctx.r1.u64 = sp;
    // Rows of the pack that are still not in the table: clashes, where the earlier pack's row was kept.
    const PPCContext saved = ctx;
    int32_t rows = -1;
    const std::string kept = RunSql(ctx, conn, "SELECT count(*) AS v FROM (SELECT * FROM filedb." + name + " EXCEPT SELECT * FROM " + name + ")", rows);
    ctx = saved;
    if (rows > 0 && kept != "0" && !kept.empty())
        Log("content: merge into %s: %s row(s) clash with rows an earlier pack added (kept those, added the rest)", name.c_str(), kept.c_str());
}
