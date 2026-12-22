#!/usr/bin/env python3
"""Host-only regression test for the DOOM E1M1 render path.
Outputs go to $DOOMAVR_TEST_OUT or /tmp/doom-avr-render-test/.
The FRAME/SPRITES stream is simulated in Python from avr/src/level1.c's
cast_ray/send_frame algorithm; it is NOT produced by the board. Requires
wad/doom1.wad (not bundled; see README Licensing).
"""
import math
import os
import sys
from pathlib import Path

os.environ.setdefault("SDL_VIDEODRIVER", "dummy")
os.environ.setdefault("SDL_AUDIODRIVER", "dummy")
os.environ.setdefault("PYGAME_HIDE_SUPPORT_PROMPT", "1")

WORK = Path(__file__).resolve().parents[3]
HOST = WORK / "host"
sys.path.insert(0, str(HOST))

import pygame
import map_data
from wad import Wad, load_palette
import client as C

OUT = Path(os.environ.get("DOOMAVR_TEST_OUT", "/tmp/doom-avr-render-test"))
OUT.mkdir(parents=True, exist_ok=True)

# --- 1. Verification des donnees E1M1 generees ---
assert map_data.MAP_NAME == "E1M1", map_data.MAP_NAME
assert tuple(map_data.START) == (1056, -3616, 90), map_data.START
assert tuple(map_data.GOAL[:2]) == (2912, -4768), map_data.GOAL
assert len(map_data.WALLS) == 302, len(map_data.WALLS)
assert len(map_data.ENEMIES) == 29, len(map_data.ENEMIES)
assert len(map_data.ITEMS) == 75, len(map_data.ITEMS)
print(f"map_data: {map_data.MAP_NAME} start={map_data.START} goal={map_data.GOAL} "
      f"walls={len(map_data.WALLS)} enemies={len(map_data.ENEMIES)} items={len(map_data.ITEMS)}")

# --- 2. Chargement WAD + caches du client ---
wad = Wad(WORK / "wad" / "doom1.wad")
palette = load_palette(wad)
pygame.init()
pygame.display.set_mode((1, 1))

textures = C.TextureCache(wad, palette)
sprites = C.SpriteCache(wad, palette)
status_bar = C.StatusBar(wad, palette)

# Textures de murs
tex_names = sorted({w[4] for w in map_data.WALLS})
missing_tex = [n for n in tex_names if n not in textures.texdefs]
assert not missing_tex, missing_tex
tex_sizes = {}
for n in tex_names:
    s = textures.get(n)
    tex_sizes[n] = s.get_size()
assert all(sz[0] > 0 and sz[1] > 0 for sz in tex_sizes.values())
print(f"textures E1M1: {len(tex_names)} uniques, toutes dans TEXTURE1 et decodees:")
for n in tex_names:
    print(f"  {n:10s} {tex_sizes[n][0]}x{tex_sizes[n][1]}")

# Sprites ennemis/objets
enemy_lumps = sorted({e[2] for e in map_data.ENEMIES if e[2]})
item_lumps = sorted({i[2] for i in map_data.ITEMS if i[2]})
blank_enemy = [e for e in map_data.ENEMIES if not e[2]]
blank_item = [i for i in map_data.ITEMS if not i[2]]
assert not blank_enemy, blank_enemy
assert all(n in wad for n in enemy_lumps + item_lumps), [
    n for n in enemy_lumps + item_lumps if n not in wad]
sprite_sizes = {}
for n in enemy_lumps + item_lumps:
    s = sprites.get(n, n in enemy_lumps)
    sprite_sizes[n] = s.get_size()
print(f"sprites: ennemis {len(enemy_lumps)} lumps tous presents; objets {len(item_lumps)} lumps "
      f"tous presents; {len(blank_item)} objets sans sprite (fallback marqueur du client)")
print("  enemy lumps:", ", ".join(enemy_lumps))
print("  item lumps:", ", ".join(item_lumps))

# Patches menu / HUD / aide
patches = ["M_DOOM", "M_NGAME", "M_OPTION", "M_LOADG", "M_SAVEG", "M_RDTHIS",
           "M_QUITG", "M_SKULL1", "M_SKULL2", "HELP1", "HELP2"]
for n in patches:
    assert n in wad, n
    s = C.patch_to_surface(wad.read(n), palette)
    assert s.get_width() > 0 and s.get_height() > 0
print(f"patches menu/aide: {len(patches)} presents et decodes (HELP2 inclus)")
assert all(n in wad for n in ["STBAR"] + [f"STTNUM{i}" for i in range(10)] + ["STTPRCNT",
           "STFST00", "STFST10", "STFST20", "STFST30", "STFST40", "STFDEAD0"])
print("HUD: STBAR, chiffres, pourcent et 6 visages presents")

# --- 3. Simulation fidele de send_frame() de level1.c au demarrage ---
px, py = float(map_data.START[0]), float(map_data.START[1])
angle_deg = map_data.START[2]
angle_rad = math.radians(angle_deg)
half_fov = math.radians(60.0) / 2.0
cos_a, sin_a = math.cos(angle_rad), math.sin(angle_rad)
NUM_COLS = C.NUM_COLS
MAX_CANDIDATES = 140


def cast_ray(ox, oy, dx, dy, candidates=None):
    best_t, best_s, best_i = -1.0, 0.0, 0xFFFF
    indices = range(len(map_data.WALLS)) if candidates is None else candidates
    for i in indices:
        x1, y1, x2, y2, _ = map_data.WALLS[i]
        bx, by = x2 - x1, y2 - y1
        denom = dx * by - dy * bx
        if denom > -1e-6 and denom < 1e-6:
            continue
        t = ((x1 - ox) * by - (y1 - oy) * bx) / denom
        if t <= 0.0:
            continue
        s = ((x1 - ox) * dy - (y1 - oy) * dx) / denom
        if s < 0.0 or s > 1.0:
            continue
        if best_i == 0xFFFF or t < best_t:
            best_t, best_i, best_s = t, i, s
    return best_t, best_i, best_s


half_fov_tan_margin = math.tan(half_fov * 1.6)
candidates = []
for i, (x1, y1, x2, y2, _) in enumerate(map_data.WALLS):
    if len(candidates) >= MAX_CANDIDATES:
        break
    fwd1 = (x1 - px) * cos_a + (y1 - py) * sin_a
    fwd2 = (x2 - px) * cos_a + (y2 - py) * sin_a
    if fwd1 <= 0.0 and fwd2 <= 0.0:
        continue
    if fwd1 > 0.0 and fwd2 > 0.0:
        side1 = -(x1 - px) * sin_a + (y1 - py) * cos_a
        side2 = -(x2 - px) * sin_a + (y2 - py) * cos_a
        r1, r2 = side1 / fwd1, side2 / fwd2
        if r1 > half_fov_tan_margin and r2 > half_fov_tan_margin:
            continue
        if r1 < -half_fov_tan_margin and r2 < -half_fov_tan_margin:
            continue
    candidates.append(i)

frame_cols = []
for col in range(NUM_COLS):
    ray_ang = angle_rad - half_fov + (col / (NUM_COLS - 1)) * (2.0 * half_fov)
    dx, dy = math.cos(ray_ang), math.sin(ray_ang)
    t, wall_i, s = cast_ray(px, py, dx, dy, candidates)
    if wall_i == 0xFFFF:
        frame_cols.append((9999, None, 0))
    else:
        corrected = max(1.0, t * math.cos(ray_ang - angle_rad))
        frame_cols.append((int(corrected), wall_i, int(s * 255.0)))

half_fov_tan = math.tan(half_fov)
sprite_list = []
for i in range(len(map_data.ENEMIES) + len(map_data.ITEMS)):
    is_enemy = i < len(map_data.ENEMIES)
    idx = i if is_enemy else i - len(map_data.ENEMIES)
    if is_enemy:
        ddx = map_data.ENEMIES[idx][0] - px
        ddy = map_data.ENEMIES[idx][1] - py
    else:
        ddx = map_data.ITEMS[idx][0] - px
        ddy = map_data.ITEMS[idx][1] - py
    fwd = ddx * cos_a + ddy * sin_a
    if fwd <= 1.0:
        continue
    side = -ddx * sin_a + ddy * cos_a
    ratio = side / fwd
    if ratio < -half_fov_tan or ratio > half_fov_tan:
        continue
    dist = math.sqrt(ddx * ddx + ddy * ddy)
    col = int(((ratio / half_fov_tan) * 0.5 + 0.5) * (NUM_COLS - 1))
    sprite_list.append(("E" if is_enemy else "I", idx, col, int(dist)))

print("simulation send_frame (Python, non materielle):")
print(f"  candidats={len(candidates)} frame_cols={len(frame_cols)} sprites_visibles={len(sprite_list)}")
print("  frame_cols=", frame_cols)
print("  sprite_list=", sprite_list)
assert any(w is not None for _, w, _ in frame_cols), "aucun mur touche au depart"
assert sprite_list, "aucun sprite visible au depart"

# --- 4. Rendu via les fonctions reelles de client.py ---
frame = C.render_game_frame(textures, sprites, C.DOOM_W * C.SCALE, C.DOOM_H * C.SCALE,
                            frame_cols, sprite_list)
full = pygame.Surface((C.DOOM_W * C.SCALE, C.DOOM_H * C.SCALE))
full.blit(frame, (0, 0))
status_bar.draw(full, 100, 0, 0, died=False)
crosshair_x, crosshair_y = C.DOOM_W * C.SCALE // 2, (C.ST_Y * C.SCALE) // 2
pygame.draw.line(full, (255, 255, 255), (crosshair_x - 8, crosshair_y),
                 (crosshair_x + 8, crosshair_y), 2)
pygame.draw.line(full, (255, 255, 255), (crosshair_x, crosshair_y - 8),
                 (crosshair_x, crosshair_y + 8), 2)
game_png = OUT / "e1m1_start_render.png"
pygame.image.save(full, str(game_png))
assert full.get_size() == (960, 600)
assert game_png.stat().st_size > 10000
# Verifie que la zone de jeu n'est pas uniforme (textures effectivement dessinees)
colors = {full.get_at((x, y))[:3] for x in range(0, 960, 20) for y in range(0, 480, 20)}
assert len(colors) > 20, len(colors)
print(f"rendu E1M1 sauvegarde: {game_png} ({game_png.stat().st_size} o), {len(colors)} couleurs echantillonnees")

# --- 5. Rendu du menu (preuve de chargement des patches) ---
logo = C.patch_to_surface(wad.read("M_DOOM"), palette)
items = [C.patch_to_surface(wad.read(n), palette) for n in C.ITEM_PATCHES]
skull = C.patch_to_surface(wad.read("M_SKULL1"), palette)
menu = pygame.Surface((C.DOOM_W * C.SCALE, C.DOOM_H * C.SCALE))
menu.fill((0, 0, 0))
menu.blit(pygame.transform.scale(logo, (logo.get_width() * C.SCALE, logo.get_height() * C.SCALE)),
          (C.LOGO_X * C.SCALE, C.LOGO_Y * C.SCALE))
for i, s in enumerate(items):
    y = C.ITEMS_Y + i * C.LINEHEIGHT
    menu.blit(pygame.transform.scale(s, (s.get_width() * C.SCALE, s.get_height() * C.SCALE)),
              (C.ITEMS_X * C.SCALE, y * C.SCALE))
menu_png = OUT / "menu.png"
pygame.image.save(menu, str(menu_png))
print(f"menu sauvegarde: {menu_png} ({menu_png.stat().st_size} o)")

print("TOUS LES TESTS HORS CARTE OK")
