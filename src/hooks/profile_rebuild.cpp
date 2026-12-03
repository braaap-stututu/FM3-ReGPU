// Profile rebuild (2026-12-03, user's request): a profile whose garage is damaged (cars sharing an Id, another car's
// parts, the pre-0.45 database bugs: GitHub #5, #9, #10) gets every car back as a fresh stock copy, without the upgrades,
// car groups and paint that broke them, while its career stays: completed events, race results, the AI rivals' history,
// track usage and every player stat (Main/Level, XP, Credits, winnings, distance, wins, ...: untouched).
//
// The request: <user>\profiles\<profile>\profile-rebuild.ini (the launcher's Profiles tab writes it, after a backup):
//   starter=<car ordinal>   optional: only used when the garage is empty (default Main/InitialCarId, the profile's first
//                           career car, or the Scion xD '09 if that is unset)
// Applied the first time the game reads the profile's credits after it loads (profile_edit.cpp's GetCredits hook: the
// profile and its tables are loaded), then renamed to profile-rebuild.applied.ini with what was done:
//   1. Upgrades of garage Ids no car has are deleted (they would go to a new car that gets that Id).
//   2. For each car (by garage Id): a fresh copy of the same car through the game's own code: sub_82288668 (garage,
//      ordinal), the add-a-car step of a purchase (sub_822892A0, which first checks the credits against the price) and of
//      rewards: a stock car with its stock parts, no credits taken; garage from sub_82363170 = the current profile's
//      (its vtable slot 80). Then the old copy's row and upgrades are deleted. Cars this install doesn't have (DLC not
//      installed) and cars the game refuses stay as they were.
//   3. The fresh copy of the old career car becomes the career car (sub_822889F8, garage + Id: Main/CareerCar); car
//      groups and the per-car livery files (ForzaProfile\Liveries\<garage Id>.liv) are cleared.
//   4. The profile is saved as the new-career setup saves it after the first car (sub_822664A8, sub_82269680(1, 0)):
//      quitting from the menus doesn't save a profile. Start the game again for a clean load. FM3 property access:
//   path object  sub_827FADE8(path, "Main/Credits", 32, 0) ... destroyed by its vtable 0x820095F8 + sub_827FAC18
//   get          sub_826F7750(variant, tree = profile+4, path), sub_8289CA68(variant) -> integer, sub_826EE228(variant)
//   set          sub_826EE8D0(variant, integer), sub_826F79B0(tree, path, variant)   (SetCredits does the same)
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "kernel/imports.h"
#include "kernel/runtime.h"
#include "kernel/thread.h"
#include "log.h"

std::string RunSql(PPCContext& ctx, uint32_t conn, const std::string& query, int32_t& rows); // part_records.cpp

PPC_EXTERN_FUNC(sub_827FADE8);
PPC_EXTERN_FUNC(sub_827FAC18);
PPC_EXTERN_FUNC(sub_826F7750);
PPC_EXTERN_FUNC(sub_8289CA68);
PPC_EXTERN_FUNC(sub_826EE228);
PPC_EXTERN_FUNC(sub_826EE8D0);
PPC_EXTERN_FUNC(sub_826F79B0);
PPC_EXTERN_FUNC(sub_82363170);
PPC_EXTERN_FUNC(sub_82288668);
PPC_EXTERN_FUNC(sub_822889F8);
PPC_EXTERN_FUNC(sub_822664A8);
PPC_EXTERN_FUNC(sub_82269680);

namespace
{
constexpr uint32_t kDbConnection = 0x82C2290C;
constexpr uint32_t kPathVtable = 0x820095F8;
constexpr uint32_t kDefaultStarter = 1061; // Scion xD '09

std::filesystem::path RequestFile() { return ContentDir().parent_path() / "profile-rebuild.ini"; }

// Guest scratch below the caller's stack: [base, base + 1024) for strings and objects, calls run below it.
struct Scratch
{
    uint32_t base;
    explicit Scratch(const PPCContext& ctx) : base((ctx.r1.u32 - 8192) & ~15u) {}
    uint32_t Sp() const { return base - 512; }
};

void Call(PPCContext& ctx, uint8_t* base, const Scratch& s, void (*fn)(PPCContext&, uint8_t*))
{
    ctx.r1.u64 = s.Sp();
    fn(ctx, base);
}

// A property path object for "Main/<name>" at s.base+256 (the string at s.base).
uint32_t MakePath(PPCContext& ctx, uint8_t* base, const Scratch& s, const std::string& path)
{
    memcpy(GuestPtr<char>(s.base), path.c_str(), path.size() + 1);
    const uint32_t obj = s.base + 256;
    memset(GuestPtr<char>(obj), 0, 64);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = s.base;
    ctx.r5.u64 = 32;
    ctx.r6.u64 = 0;
    Call(ctx, base, s, sub_827FADE8);
    return obj;
}

void FreePath(PPCContext& ctx, uint8_t* base, const Scratch& s, uint32_t obj)
{
    PPC_STORE_U32(obj, kPathVtable);
    ctx.r3.u64 = obj;
    Call(ctx, base, s, sub_827FAC18);
}

uint32_t GetInt(PPCContext& ctx, uint8_t* base, uint32_t profile, const std::string& path)
{
    const Scratch s(ctx);
    const uint32_t obj = MakePath(ctx, base, s, path), variant = s.base + 384;
    memset(GuestPtr<char>(variant), 0, 32);
    ctx.r3.u64 = variant;
    ctx.r4.u64 = PPC_LOAD_U32(profile + 4);
    ctx.r5.u64 = obj;
    Call(ctx, base, s, sub_826F7750);
    Call(ctx, base, s, sub_8289CA68); // r3 = the variant (returned by the getter)
    const uint32_t value = ctx.r3.u32;
    ctx.r3.u64 = variant;
    Call(ctx, base, s, sub_826EE228);
    FreePath(ctx, base, s, obj);
    return value;
}

void SetInt(PPCContext& ctx, uint8_t* base, uint32_t profile, const std::string& path, uint32_t value)
{
    const Scratch s(ctx);
    const uint32_t obj = MakePath(ctx, base, s, path), variant = s.base + 384;
    memset(GuestPtr<char>(variant), 0, 32);
    ctx.r3.u64 = variant;
    ctx.r4.u64 = value;
    Call(ctx, base, s, sub_826EE8D0);
    const uint32_t v = ctx.r3.u32;
    ctx.r3.u64 = PPC_LOAD_U32(profile + 4);
    ctx.r4.u64 = obj;
    ctx.r5.u64 = v;
    Call(ctx, base, s, sub_826F79B0);
    FreePath(ctx, base, s, obj);
}

// The game's own "give the player this car" (a stock car): returns its garage Id, 0 when it failed (garage full, ...).
uint32_t GiveCar(PPCContext& ctx, uint8_t* base, uint32_t ordinal)
{
    const Scratch s(ctx);
    Call(ctx, base, s, sub_82363170);
    const uint32_t garage = ctx.r3.u32;
    if (!garage)
        return 0;
    const uint32_t out = s.base + 512 - 64, id = out + 8, ref = out + 16;
    PPC_STORE_U32(out, 0);
    PPC_STORE_U32(id, 0);
    PPC_STORE_U32(ref, 0);
    PPC_STORE_U8(s.Sp() + 87, 0); // the 9th argument (a byte on the caller's stack), as the purchase passes it
    ctx.r3.u64 = out;
    ctx.r4.u64 = garage;
    ctx.r5.u64 = ordinal;
    ctx.r6.u64 = 1;
    ctx.r7.u64 = id;
    ctx.r8.u64 = 0;
    ctx.r9.u64 = ref; // an empty reference (the purchase passes one holding 0)
    ctx.r10.u64 = 0;
    Call(ctx, base, s, sub_82288668);
    const uint32_t made = PPC_LOAD_U32(out), garageId = PPC_LOAD_U32(id);
    if (made) // release the reference the call handed back
    {
        ctx.r3.u64 = made;
        ctx.r1.u64 = s.Sp();
        GuestCall(ctx, PPC_LOAD_U32(PPC_LOAD_U32(made) + 8));
    }
    return garageId;
}

// The game's "this is the career car" (checks the garage row, then writes Main/CareerCar).
void SetCareerCar(PPCContext& ctx, uint8_t* base, uint32_t garageId)
{
    const Scratch s(ctx);
    Call(ctx, base, s, sub_82363170);
    const uint32_t garage = ctx.r3.u32;
    if (!garage)
        return;
    ctx.r3.u64 = garage;
    ctx.r4.u64 = garageId;
    Call(ctx, base, s, sub_822889F8);
}

// Saves the profile as the new-career setup does after giving the first car (sub_823E1D90): sub_822664A8(profile), then
// sub_82269680(profile, 1, 0) (writes the profile's tables and values to its save).
void SaveProfile(PPCContext& ctx, uint8_t* base, uint32_t profile)
{
    const Scratch s(ctx);
    ctx.r3.u64 = profile;
    Call(ctx, base, s, sub_822664A8);
    ctx.r3.u64 = profile;
    ctx.r4.u64 = 1;
    ctx.r5.u64 = 0;
    Call(ctx, base, s, sub_82269680);
}

std::string Sql(PPCContext& ctx, const std::string& q, int32_t& rows) { return RunSql(ctx, LoadBE32(kDbConnection), q, rows); }
} // namespace

// Called from GetCredits (profile_edit.cpp) with the profile; true when a rebuild ran. Only at the first read of a
// session's profile (right after it loads, in the menus): a request written while the game runs waits for the next start,
// so a garage is never pulled from under a race.
bool ProfileRebuild(PPCContext& ctx, uint8_t* base, uint32_t profile)
{
    static uint32_t checked = 0;
    if (!profile || checked == profile)
        return false;
    checked = profile;
    std::error_code ec;
    if (!std::filesystem::exists(RequestFile(), ec) || !PPC_LOAD_U32(kDbConnection))
        return false;
    uint32_t request = 0; // starter=: only for an empty garage
    if (std::ifstream in(RequestFile()); in)
        for (std::string line; std::getline(in, line);)
            if (line.rfind("starter=", 0) == 0)
                request = uint32_t(strtoul(line.c_str() + 8, nullptr, 10));
    const PPCContext saved = ctx;
    std::string report;
    const uint32_t initial = GetInt(ctx, base, profile, "Main/InitialCarId");
    const uint32_t oldCareer = GetInt(ctx, base, profile, "Main/CareerCar");
    int32_t rows = -1;
    const std::string before = Sql(ctx, "SELECT count(*) AS v FROM Profile0_Career_Garage", rows);
    // Upgrades left behind by cars that are gone (#9's profile had 11 under a free garage Id): a new car could get that
    // Id and inherit them, so they go first (harmless whatever happens next: no car uses them).
    Sql(ctx, "DELETE FROM Profile0_Career_PurchasedParts WHERE GarageId IS NULL OR GarageId NOT IN "
             "(SELECT Id FROM Profile0_Career_Garage WHERE Id IS NOT NULL)", rows);
    Sql(ctx, "DELETE FROM Profile0_Career_Garage WHERE Id IS NULL", rows);

    // The cars: garage Id, car ordinal, and whether this install has the car (DLC may be missing).
    struct Car { uint32_t oldId, ordinal; bool known; };
    std::vector<Car> cars;
    const int count = atoi(Sql(ctx, "SELECT count(*) AS v FROM Profile0_Career_Garage", rows).c_str());
    for (int i = 0; i < count && i < 600; i++)
    {
        const std::string v = Sql(ctx, "SELECT Id || ':' || ifnull(CarId, 0) || ':' || (SELECT count(*) FROM Data_Car d WHERE d.Id = g.CarId) "
                                       "AS v FROM Profile0_Career_Garage g ORDER BY Id LIMIT 1 OFFSET " + std::to_string(i), rows);
        Car c{};
        unsigned known = 0;
        if (sscanf(v.c_str(), "%u:%u:%u", &c.oldId, &c.ordinal, &known) == 3)
        {
            c.known = known != 0;
            cars.push_back(c);
        }
    }
    for (auto& c : cars)
        c.known = c.known && c.ordinal;

    // Each car the install has: a fresh stock copy through the game's own code, then the old copy goes with its
    // upgrades (one at a time, so the garage never needs room for both sets).
    std::vector<uint32_t> fresh;
    uint32_t career = 0;
    int readded = 0, failed = 0, unknown = 0;
    for (const Car& c : cars)
    {
        if (!c.known)
        {
            unknown++;
            fresh.push_back(c.oldId); // kept as it is: this install doesn't have the car
            continue;
        }
        const uint32_t id = GiveCar(ctx, base, c.ordinal);
        if (!id)
        {
            failed++;
            fresh.push_back(c.oldId);
            continue;
        }
        const std::string old = std::to_string(c.oldId);
        Sql(ctx, "DELETE FROM Profile0_Career_PurchasedParts WHERE GarageId = " + old, rows);
        Sql(ctx, "DELETE FROM Profile0_Career_Garage WHERE Id = " + old, rows);
        fresh.push_back(id);
        readded++;
        if (c.oldId == oldCareer)
            career = id;
    }
    // An empty garage (or nothing it could add): the starter.
    if (readded == 0 && unknown == 0)
    {
        uint32_t starter = request;
        if (!starter)
            starter = initial ? initial : kDefaultStarter;
        if (Sql(ctx, "SELECT count(*) AS v FROM Data_Car WHERE Id = " + std::to_string(starter), rows) == "1")
            if (const uint32_t id = GiveCar(ctx, base, starter))
                fresh.push_back(career = id), readded++;
    }
    if (readded == 0)
    {
        report = "failed: no car could be added again (" + std::to_string(failed) + " failed, " + std::to_string(unknown) +
            " not in this install); nothing was saved";
        Log("profile rebuild: %s", report.c_str());
    }
    else
    {
        if (!career) // the career car was one that couldn't be re-added: the first fresh car
            for (size_t i = 0; i < cars.size() && !career; i++)
                if (cars[i].known && fresh[i] != cars[i].oldId)
                    career = fresh[i];
        if (!career)
            career = fresh.back();
        SetCareerCar(ctx, base, career);
        Sql(ctx, "DELETE FROM Profile0_Career_CarGroups", rows);
        Sql(ctx, "UPDATE Profile0_Career_Garage SET CarGroup = 0", rows);
        const std::string after = Sql(ctx, "SELECT count(*) AS v FROM Profile0_Career_Garage", rows);
        const std::string parts = Sql(ctx, "SELECT count(*) AS v FROM Profile0_Career_PurchasedParts", rows);
        int liveries = 0;
        const auto livDir = ContentDir() / "00000001" / "ForzaProfile" / "Liveries";
        for (const auto& f : std::filesystem::directory_iterator(livDir, ec))
            if (f.path().extension() == ".liv" && std::filesystem::remove(f.path(), ec))
                liveries++;
        const uint32_t now = GetInt(ctx, base, profile, "Main/CareerCar");
        const std::string stats = "level " + std::to_string(GetInt(ctx, base, profile, "Main/Level")) + ", XP " +
            std::to_string(GetInt(ctx, base, profile, "Main/XP")) + ", credits " + std::to_string(GetInt(ctx, base, profile, "Main/Credits")) +
            ", races " + std::to_string(GetInt(ctx, base, profile, "Main/NumRaces")) + ", event results " +
            Sql(ctx, "SELECT count(*) AS v FROM Profile0_Career_EventResults", rows) + ", race results " +
            Sql(ctx, "SELECT count(*) AS v FROM Profile0_Career_RaceResults", rows);
        report = "garage " + before + " car(s) -> " + after + ": " + std::to_string(readded) + " re-added as stock cars" +
            (failed ? ", " + std::to_string(failed) + " could not be added (kept as they were)" : "") +
            (unknown ? ", " + std::to_string(unknown) + " not in this install (kept as they were)" : "") + "; upgrades left " + parts +
            "; career car " + std::to_string(oldCareer) + " -> " + std::to_string(now) + "; " + std::to_string(liveries) +
            " livery file(s) removed; kept: " + stats;
        SaveProfile(ctx, base, profile);
        Log("profile rebuild: %s; profile saved", report.c_str());
    }
    ctx = saved;
    const auto done = RequestFile().parent_path() / "profile-rebuild.applied.ini";
    std::filesystem::remove(done, ec);
    std::filesystem::rename(RequestFile(), done, ec);
    if (std::ofstream out(done, std::ios::app); out)
        out << "result=" << report << "\r\n";
    return readded != 0;
}
