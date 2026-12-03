"""Project Forza Plus 3 (PFP-3) as a loose-file mod for this port, built from the mod's own release folder.

PFP-3 was made for Xenia on the original FM3 (default.xex 0.0.0.4, media 0CC8C158) and is installed by replacing game
files. This port runs the Ultimate Collection (0.0.0.8), whose game database has 95 more cars (the marketplace packs
the UC put on its discs) and Disc 2's packs. So the mod's gamedb.slt can't simply replace ours. Instead this script
builds a database = ours with PFP-3's data on top, and writes it with PFP-3's settings files as a mod folder:

    <user>/mods/pfp3@<variant>/game/Media/DB/gamedb.slt      (the merged database)
    <user>/mods/pfp3@<variant>/game/Media/{Audio,Effects,GameTunableSettings,Physics}/...   (PFP-3's files, as shipped)

The game opens these in place of the disc's (src/kernel/imports_io.cpp, "mods:" in the log); no game file changes.

How the database is merged, per table (column layouts are the same in both games):
  * PFP-3's rows = its game-mode database plus the mode's "DLC DBs" (each pack's media/db/patch/*_merge.slt, in
    priority order, first row of a key wins). Those DLC databases cover every one of the UC's extra cars, and also the
    Stig's Garage, Pre-Order and Community packs.
  * Tables tied to a car (a CarId / CarID / Ordinal column, Data_Car, CarTrackOffsets): PFP-3's rows, plus ours for cars
    PFP-3 doesn't have (none with the full DLC set).
  * Tables tied to an engine (EngineID: turbos, superchargers, intercoolers, torque curves...): PFP-3's rows, plus
    ours for engines it doesn't have. PFP-3 rebuilt the forced-induction kits, so our old kits must not stay beside them.
  * Tables tied to a track (TrackId, Tracks_id, Tracks): PFP-3's rows, plus ours for tracks it doesn't have (Disc 2's
    track packs).
  * Tables PFP-3 rewrote (career rewards, event entrants, backfire levels): PFP-3's rows only.
  * Other tables: PFP-3's rows, plus ours whose key (or whole row, without a key) it doesn't have.
  * Data_Car keeps our IsInstalled: whether a car is installed stays with the content packs you have.
Content packs that clash with these rows at load keep the rows from this database (the merge fix in
src/hooks/part_records.cpp), so your own DLC supplies the cars' models and PFP-3 their data.

Left out on purpose: PFP-3's default.xex (the original FM3 0.0.0.4 with 5 file names renamed in its file-hash table so
the edited files pass; the game does the same for any mod-replaced file: ModsUnhashReplacedFiles in imports_io.cpp),
its TrackSettings.xml files (they switch shadows and specular off to work around Xenia bugs), the PhysicsSettings
variants for higher frame rates (this port steps the game at any rate), the Xenia config and its DLC package copies.

    python -I tools/pfp3_mod.py "<PFP-3 folder>" --game "<game folder>" --user out/user [--mode all|normal|hard|sandbox|vanilla]
                                [--harder-ai] [--report]

Every mode is built by default, each with and without its Harder AI database, as variants of one mod group:
<user>/mods/pfp3@normal, pfp3@normal-harder-ai, pfp3@hard, ... The game uses only the one settings.ini mod_pfp3=<variant>
(or FM3_MOD_PFP3) names; none when it is unset or off (src/kernel/imports_io.cpp ModFolderActive; launcher: Mods).
PFP-3's own text files are copied to <user>/mods/_pfp3-info.
"""
import argparse
import os
import re
import shutil
import sqlite3
import sys

MODES = {"normal": "Normal Mode", "hard": "Hard Mode", "sandbox": "Sandbox Mode", "vanilla": "Vanilla Mode"}
SETTINGS = ["Audio", "Effects", "GameTunableSettings", "Physics"]  # PFP-3's Media folders taken as shipped
OWNED = {"Rewards_DriverLevelv3", "EventParticipants", "BackfireLevels"}  # PFP-3's rows only
CAR_COLUMNS = {"carid", "car_id", "ordinal"}
TRACK_COLUMNS = {"trackid", "track_id", "tracks_id"}
ENGINE_COLUMNS = {"engineid"}


def find(root, *parts):
    """A path under root, matching each part case-insensitively (the mod mixes Media/media)."""
    path = root
    for part in parts:
        names = {n.lower(): n for n in os.listdir(path)}
        if part.lower() not in names:
            return None
        path = os.path.join(path, names[part.lower()])
    return path


def dlc_databases(mode_dir):
    """The mode's DLC merge databases, in the game's priority order (the number in the file name)."""
    found = []
    root = find(mode_dir, "DLC DBs")
    if not root:
        return found
    for pack in sorted(os.listdir(root)):
        for dirpath, _, files in os.walk(os.path.join(root, pack)):
            for f in files:
                m = re.match(r"(\d+)_merge\.slt$", f, re.I)
                if m:
                    found.append((int(m.group(1)), pack, os.path.join(dirpath, f)))
    return sorted(found)


def q(name):
    return "[" + name.replace("]", "]]") + "]"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pfp", help="the Project Forza Plus 3 folder")
    ap.add_argument("--game", required=True, help="the game folder (Disc 1: default.xex, Media)")
    ap.add_argument("--user", required=True, help="the user folder (mods are written to <user>/mods)")
    ap.add_argument("--mode", default="all", choices=sorted(MODES) + ["all"], help="one mode, or all (default)")
    ap.add_argument("--harder-ai", action="store_true", help="with --mode: the mode's optional Harder AI database")
    ap.add_argument("--report", action="store_true", help="print what each table got")
    a = ap.parse_args()
    variants = [(m, h) for m in MODES for h in (False, True)] if a.mode == "all" else [(a.mode, a.harder_ai)]
    mods = os.path.join(a.user, "mods")
    os.makedirs(mods, exist_ok=True)
    if os.path.isdir(os.path.join(mods, "pfp3")):  # the single folder of the first version
        shutil.rmtree(os.path.join(mods, "pfp3"))
    for mode, harder in variants:
        build(a, mode, harder, VARIANT_FOLDER(mode, harder))
    docs = find(a.pfp, "Install Instructions and Other Info")
    if docs:  # PFP-3's own text files, for reading ('_': never loaded as a mod)
        dest = os.path.join(mods, "_pfp3-info")
        os.makedirs(dest, exist_ok=True)
        for f in os.listdir(docs):
            if f.lower().endswith(".txt"):
                shutil.copyfile(os.path.join(docs, f), os.path.join(dest, f))
        fps = find(a.pfp, "Main Game Changes", "PhysicsSettings.ini for higher FPS")
        if fps:
            for f in os.listdir(fps):
                if f.lower().endswith(".txt"):
                    shutil.copyfile(os.path.join(fps, f), os.path.join(dest, "Physics - " + f))
        with open(os.path.join(dest, "README - in this port.txt"), "w", encoding="utf-8") as f:
            f.write(PORT_NOTES)
    print("Choose a mode with settings.ini mod_pfp3=<normal|hard|sandbox|vanilla>[-harder-ai] (or FM3_MOD_PFP3), off = none.")


PORT_NOTES = """Project Forza Plus 3 in FM3-ReGPU (written by tools/pfp3_mod.py)

The other files here are PFP-3's own notes, made for Xenia. In this port:

- Installing: nothing to replace. The mod is built from the PFP-3 release folder into mods\\pfp3@<mode> folders; the game
  files, its default.xex and your DLC stay as they are. PFP-3's default.xex only renamed five entries of the game's
  file-hash table so its edited files load; this port does that by itself for any file a mod replaces.
- Switching career modes: the launcher's Mods tab (or settings.ini mod_pfp3=normal | hard | sandbox | vanilla,
  each also with -harder-ai; off = the plain game). PFP-3 suggests a new profile per mode, and so do we: each profile
  remembers the mode it was started or converted with (profiles\\<name>\\mods.ini), and the launcher shows it and warns
  when it is about to be played with another mode or without the mod.
- DLC: not needed from PFP-3's folder. Its car data for every DLC car is in the mod's database; the cars' models come from
  your own Disc 2 and DLC packs, installed with the launcher.
- Higher frame rates (Physics - If you do not see your fps here.txt): not needed. PFP-3 raised CarPhysicsUpdateHz with the
  frame rate so the AI kept cornering properly; this port runs the AI 60 times a second at any frame rate instead
  (FM3_AI_HZ, the fix the FM2 port found), with PFP-3's own physics rate.
- Camera field of view (Instructions - Changing Camera FOV.txt): put your edited copy of Media\\Camera\\CameraSettings.ini
  in a mod folder of its own, mods\\my-fov\\game\\Media\\Camera\\CameraSettings.ini, instead of editing the game files.
- Best visual quality / Xenia config: don't apply. The shadows PFP-3 switched off for Xenia are left on here (its
  TrackSettings.xml files are not used).
- Not included: the skip-intro saves.
"""


def VARIANT_FOLDER(mode, harder):
    return "pfp3@" + mode + ("-harder-ai" if harder else "")


def build(a, mode, harder_ai, name):
    base_db = find(a.game, "Media", "DB", "gamedb.slt")
    mode_dir = find(a.pfp, "Game Mode DBs", MODES[mode])
    changes = find(a.pfp, "Main Game Changes", "Media")
    if not base_db or not mode_dir or not changes:
        sys.exit("Not found: the game's Media/DB/gamedb.slt, the PFP-3 folder's 'Game Mode DBs/%s' or 'Main Game Changes/Media'." % MODES[mode])
    pfp_db = find(mode_dir, "Harder AI", "gamedb.slt") if harder_ai else find(mode_dir, "gamedb.slt")
    if not pfp_db:
        sys.exit("No gamedb.slt for that mode in the PFP-3 folder.")

    out_root = os.path.join(a.user, "mods", name, "game")
    out_media = os.path.join(out_root, "Media")
    tmp = os.path.join(a.user, "mods", "." + name + ".building.slt")  # '.' = not loaded while it is built
    os.makedirs(os.path.dirname(tmp), exist_ok=True)
    shutil.copyfile(base_db, tmp)

    db = sqlite3.connect(tmp)
    db.execute("ATTACH ? AS pfp", (pfp_db,))
    tables = [r[0] for r in db.execute("SELECT name FROM main.sqlite_master WHERE type='table' ORDER BY name")]
    pfp_tables = {r[0] for r in db.execute("SELECT name FROM pfp.sqlite_master WHERE type='table'")}

    # PFP-3's rows: the mode database, then each DLC merge database (first row of a key wins).
    for t in tables:
        if t in pfp_tables:
            db.execute(f"CREATE TEMP TABLE {q('pf_' + t)} AS SELECT * FROM pfp.{q(t)} WHERE 0")
            cols = [r[1] for r in db.execute(f"PRAGMA main.table_info({q(t)})")]
            pk = [r[1] for r in db.execute(f"PRAGMA main.table_info({q(t)})") if r[5]]
            if pk:
                db.execute(f"CREATE UNIQUE INDEX temp.{q('pfk_' + t)} ON {q('pf_' + t)} ({','.join(q(c) for c in pk)})")
            db.execute(f"INSERT OR IGNORE INTO {q('pf_' + t)} SELECT * FROM pfp.{q(t)}")
    dlcs = dlc_databases(mode_dir)
    for prio, pack, path in dlcs:
        db.execute("ATTACH ? AS dlc", (path,))
        for (t,) in db.execute("SELECT name FROM dlc.sqlite_master WHERE type='table'").fetchall():
            if t in tables and t in pfp_tables:
                try:
                    db.execute(f"INSERT OR IGNORE INTO {q('pf_' + t)} SELECT * FROM dlc.{q(t)}")
                except sqlite3.OperationalError as e:
                    print(f"  {pack}: {t}: {e}", file=sys.stderr)
        db.commit()
        db.execute("DETACH dlc")

    pf_cars = {r[0] for r in db.execute("SELECT Id FROM temp.pf_Data_Car")}
    pf_tracks = {r[0] for r in db.execute("SELECT id FROM temp.pf_Tracks")}
    our_installed = dict(db.execute("SELECT Id, IsInstalled FROM main.Data_Car"))

    changed = 0
    for t in tables:
        if t not in pfp_tables:
            continue
        info = list(db.execute(f"PRAGMA main.table_info({q(t)})"))
        cols = [r[1] for r in info]
        pk = [r[1] for r in info if r[5]]
        lower = [c.lower() for c in cols]
        car = "Id" if t in ("Data_Car", "CarTrackOffsets", "Data_CarBody") else next((c for c in cols if c.lower() in CAR_COLUMNS), None)
        track = "id" if t == "Tracks" else next((c for c in cols if c.lower() in TRACK_COLUMNS), None)
        engine = None if t == "Data_Engine" else next((c for c in cols if c.lower() in ENGINE_COLUMNS), None)
        before = db.execute(f"SELECT count(*) FROM main.{q(t)}").fetchone()[0]
        same = db.execute(f"SELECT count(*) FROM (SELECT * FROM main.{q(t)} EXCEPT SELECT * FROM temp.{q('pf_' + t)})").fetchone()[0] == 0 and \
            db.execute(f"SELECT count(*) FROM (SELECT * FROM temp.{q('pf_' + t)} EXCEPT SELECT * FROM main.{q(t)})").fetchone()[0] == 0
        if same:
            continue
        # Our rows that stay.
        if t in OWNED:
            keep, rule = "0", "PFP-3's"
        elif car:
            keep, rule = f"{q(car)} NOT IN (SELECT {q('Id')} FROM temp.pf_Data_Car)", f"by car ({car})"
        elif engine:
            keep, rule = f"{q(engine)} NOT IN (SELECT EngineID FROM temp.pf_Data_Engine)", f"by engine ({engine})"
        elif track:
            keep, rule = f"{q(track)} NOT IN (SELECT id FROM temp.pf_Tracks)", f"by track ({track})"
        elif pk:
            keep = "(" + ",".join(q(c) for c in pk) + ") NOT IN (SELECT " + ",".join(q(c) for c in pk) + f" FROM temp.{q('pf_' + t)})" \
                if len(pk) > 1 else f"{q(pk[0])} NOT IN (SELECT {q(pk[0])} FROM temp.{q('pf_' + t)})"
            rule = "by key"
        else:
            keep, rule = "1", "union"
        db.execute(f"CREATE TEMP TABLE keep AS SELECT * FROM main.{q(t)} WHERE {keep}")
        db.execute(f"DELETE FROM main.{q(t)}")
        db.execute(f"INSERT OR IGNORE INTO main.{q(t)} SELECT * FROM temp.{q('pf_' + t)}")
        if rule == "union":
            db.execute(f"INSERT INTO main.{q(t)} SELECT * FROM temp.keep EXCEPT SELECT * FROM main.{q(t)}")
        else:
            db.execute(f"INSERT OR IGNORE INTO main.{q(t)} SELECT * FROM temp.keep")
        kept = db.execute("SELECT count(*) FROM temp.keep").fetchone()[0]
        db.execute("DROP TABLE temp.keep")
        after = db.execute(f"SELECT count(*) FROM main.{q(t)}").fetchone()[0]
        changed += 1
        if a.report:
            print(f"{t:40} {rule:22} rows {before:5} -> {after:5} (ours kept {kept})")

    # Installed stays with the content packs you have.
    db.executemany("UPDATE main.Data_Car SET IsInstalled = ? WHERE Id = ?", [(v, k) for k, v in our_installed.items()])
    db.commit()
    db.execute("DETACH pfp")
    db.execute("VACUUM")
    db.close()

    if os.path.isdir(out_root):
        shutil.rmtree(out_root)
    os.makedirs(os.path.join(out_media, "DB"))
    os.replace(tmp, os.path.join(out_media, "DB", "gamedb.slt"))
    copied = 0
    for folder in SETTINGS:
        src = find(changes, folder)
        if not src:
            continue
        for dirpath, _, files in os.walk(src):
            for f in files:
                rel = os.path.relpath(os.path.join(dirpath, f), changes)
                dest = os.path.join(out_media, rel)
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                shutil.copyfile(os.path.join(dirpath, f), dest)
                copied += 1
    with open(os.path.join(a.user, "mods", name, "README.txt"), "w", encoding="utf-8") as f:
        f.write(f"Project Forza Plus 3, {MODES[mode]}{' with Harder AI' if harder_ai else ''}, built by tools/pfp3_mod.py.\n"
                f"Used when settings.ini has mod_pfp3={name.split('@')[1]} (launcher: Mods). PFP-3's own notes: ../_pfp3-info\n")
    print(f"PFP-3 {MODES[mode]}{' (Harder AI)' if harder_ai else ''}: {changed} tables changed, "
          f"{len(dlcs)} DLC databases, {len(pf_cars)} cars, {copied} settings files -> {os.path.join(a.user, 'mods', name)}")


if __name__ == "__main__":
    main()
