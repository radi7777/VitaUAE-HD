#!/usr/bin/env python3
"""The on-screen keyboard: an Amiga 500, as wide as the screen.

Writes keyboard.svg and ../keyboard_layout.h. The picture holds the German and
then the US keyboard, each three times, one below the other: as it is, and only
the caps in the colours of the chosen key and of a key that is held down. Below
them are the hints in German and English.
"""
import html, os

U, ROW, TOP, LEFT = 41, 40, 14, 14     # size of a key, upper left corner
FROW = 8                               # gap below the function keys
W, H = 960, 270
CLUSTER, PAD = 15 + 0.35, 18 + 0.7     # left side of the cursor keys and of the number pad

keys = []  # code, row, x, width in keys, rows, light?, legend lines, size


def key(code, row, x, w, text, light=True, rows=1, size=None, kind=''):
    keys.append((code, row, x, w, rows, light, text, size, kind))


def run(row, x, codes, texts):
    for c, t in zip(codes, texts):
        key(c, row, x, 1, t)
        x += 1


key(0x45, 0, 0, 1.25, ['Esc'], False)
for i in range(10):
    key(0x50 + i, 0, 1.85 + i * 1.25 + (0.6 if i > 4 else 0), 1.25, ['F%d' % (i + 1)], False)
run(1, 0, range(0x00, 0x0E), [['~', '`'], ['!', '1'], ['@', '2'], ['#', '3'], ['$', '4'], ['%', '5'], ['^', '6'], ['&', '7'],
                              ['*', '8'], ['(', '9'], [')', '0'], ['_', '-'], ['+', '='], ['|', '\\']])
key(0x41, 1, 14, 1, [], False, kind='back')
key(0x42, 2, 0, 1.5, [], False, kind='tab')
run(2, 1.5, range(0x10, 0x1C), [[c] for c in 'QWERTYUIOP'] + [['{', '['], ['}', ']']])
key(0x44, 2, 13.5, 1.5, [], False, kind='return')
key(0x63, 3, 0, 1, ['Ctrl'], False)
key(0x62, 3, 1, 1, ['Caps', 'Lock'], False, size=11)
run(3, 2, range(0x20, 0x2C), [[c] for c in 'ASDFGHJKL'] + [[':', ';'], ['"', "'"], []])
key(0x44, 3, 14, 1, [], False, kind='return2')
key(0x60, 4, 0, 1.5, ['Shift'], False)
run(4, 1.5, range(0x30, 0x3B), [['>', '<']] + [[c] for c in 'ZXCVBNM'] + [['<', ','], ['>', '.'], ['?', '/']])
key(0x61, 4, 12.5, 2.5, ['Shift'], False)
key(0x64, 5, 0.75, 1.25, ['Alt'], False)
key(0x66, 5, 2, 1.25, ['A'], False, kind='amiga')
key(0x40, 5, 3.25, 8.5, [])
key(0x67, 5, 11.75, 1.25, ['A'], False, kind='amiga full')
key(0x65, 5, 13, 1.25, ['Alt'], False)

key(0x46, 1, CLUSTER, 1.5, ['Del'], False)
key(0x5F, 1, CLUSTER + 1.5, 1.5, ['Help'], False)
key(0x4C, 4, CLUSTER + 1, 1, [], False, kind='up')
key(0x4F, 5, CLUSTER, 1, [], False, kind='left')
key(0x4D, 5, CLUSTER + 1, 1, [], False, kind='down')
key(0x4E, 5, CLUSTER + 2, 1, [], False, kind='right')

run(1, PAD, (0x5A, 0x5B, 0x5C, 0x5D), (['('], [')'], ['/'], ['*']))
run(2, PAD, (0x3D, 0x3E, 0x3F, 0x4A), (['7'], ['8'], ['9'], ['-']))
run(3, PAD, (0x2D, 0x2E, 0x2F, 0x5E), (['4'], ['5'], ['6'], ['+']))
run(4, PAD, (0x1D, 0x1E, 0x1F), (['1'], ['2'], ['3']))
key(0x43, 4, PAD + 3, 1, ['Ent'], False, rows=2, size=13)
key(0x0F, 5, PAD, 2, ['0'])
key(0x3C, 5, PAD + 2, 1, ['.'])


# What is different on the German keyboard.
GERMAN = dict(zip(range(0x00, 0x0E), [['~', '`'], ['!', '1'], ['"', '2'], ['§', '3'], ['$', '4'], ['%', '5'], ['&', '6'], ['/', '7'],
                                      ['(', '8'], [')', '9'], ['=', '0'], ['?', 'ß'], ['`', '´'], ['|', '\\']]))
GERMAN.update({0x15: ['Z'], 0x31: ['Y'], 0x1A: ['Ü'], 0x1B: ['*', '+'], 0x29: ['Ö'], 0x2A: ['Ä'], 0x2B: ['^', '#'],
               0x38: [';', ','], 0x39: [':', '.'], 0x3A: ['_', '-']})


def rect(k):
    code, row, x, w, rows = k[:5]
    x0, x1 = round(LEFT + x * U), round(LEFT + (x + w) * U)
    y = TOP + row * ROW + (FROW if row else 0)
    return x0 + 1, y + 1, x1 - x0 - 2, rows * ROW - 2


ARROWS = {'up': (0, -1), 'down': (0, 1), 'left': (-1, 0), 'right': (1, 0)}


def arrow(cx, cy, dx, dy, n, color):
    """A line of length 2n with a head, centred."""
    x, y = cx + dx * n, cy + dy * n
    return (f'<path d="M{cx - dx * n} {cy - dy * n}L{x} {y}M{x - dx * 5 - dy * 5} {y - dy * 5 - dx * 5}L{x} {y}'
            f'L{x - dx * 5 + dy * 5} {y - dy * 5 + dx * 5}" fill="none" stroke="{color}" stroke-width="2" '
            f'stroke-linecap="round" stroke-linejoin="round"/>')


def cap(k, style, german):
    code, row, _, _, rows, light, text, size, kind = k
    if german:
        text = GERMAN.get(code, text)
    x, y, w, h = rect(k)
    edge, side, top, ink = {
        'plain': ('#6f675a', '#b3a991', '#eee7d4', '#3a352d') if light else ('#5b5549', '#837b6c', '#b5ac9b', '#2c2822'),
        'chosen': ('#7a3c00', '#c96a0c', '#ffa63d', '#2a1400'),
        'held': ('#123f74', '#1d62ad', '#5cabf5', '#04162b'),
    }[style]
    s = [f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="5" fill="{edge}"/>',
         f'<rect x="{x + 1}" y="{y + 1}" width="{w - 2}" height="{h - 2}" rx="4" fill="{side}"/>']
    tx, ty, tw, th = x + 4, y + 2, w - 8, h - 9   # the upper face
    s.append(f'<rect x="{tx}" y="{ty}" width="{tw}" height="{th}" rx="4" fill="{top}"/>')
    s.append(f'<rect x="{tx + 2}" y="{ty + 1}" width="{tw - 4}" height="1" fill="#fff" opacity="0.45"/>')
    cx, cy = tx + tw / 2, ty + th / 2

    def label(t, lx, ly, n, anchor='middle', extra=''):
        s.append(f'<text x="{lx}" y="{ly}" font-size="{n}" text-anchor="{anchor}" fill="{ink}" {extra}>{html.escape(t)}</text>')

    if kind in ARROWS:
        s.append(arrow(cx, cy, *ARROWS[kind], 7, ink))
    elif kind == 'back':
        s.append(arrow(cx, cy, -1, 0, 9, ink))
    elif kind == 'tab':
        s.append(arrow(cx, cy - 5, -1, 0, 10, ink) + arrow(cx, cy + 6, 1, 0, 10, ink))
    elif kind == 'return':
        label('Return', cx, cy + 4.5, 13)
    elif kind == 'return2':
        s.append(arrow(cx, cy + 4, -1, 0, 8, ink) + f'<path d="M{cx + 8} {cy + 4}V{cy - 7}" stroke="{ink}" stroke-width="2" stroke-linecap="round"/>')
    elif kind.startswith('amiga'):
        extra = 'font-style="italic" font-family="Georgia, serif" font-weight="700"'
        if 'full' not in kind:
            extra += f' style="fill:none;stroke:{ink};stroke-width:1.1"'
        label('A', cx, cy + 8, 23, extra=extra)
    elif len(text) == 2 and light:
        label(text[0], cx, ty + 13, 14)
        label(text[1], cx, ty + 27, 14)
    elif len(text) == 2:
        label(text[0], cx, cy - 1.5, size)
        label(text[1], cx, cy + 10, size)
    elif text:
        n = size or (19 if light else 15)
        label(text[0], cx, cy + n * 0.36, n)
    return ''.join(s)


def case():
    right = LEFT + PAD * U + 4 * U
    x = LEFT + CLUSTER * U
    s = [f'<rect width="{W}" height="{H}" fill="url(#case)"/>', f'<rect width="{W}" height="2" fill="#fffaf0" opacity="0.8"/>']
    blocks = [[k for k in keys if k[1] == 0 and k[2] < 1.3], [k for k in keys if k[1] == 0 and 1.3 < k[2] < 8],
              [k for k in keys if k[1] == 0 and k[2] > 8], [k for k in keys if 0 < k[1] < 5 and k[2] < 15],
              [k for k in keys if k[1] == 5 and k[2] < 15],
              [k for k in keys if k[1] == 1 and 15 < k[2] < 18.5], [k for k in keys if k[0] == 0x4C],
              [k for k in keys if k[0] in (0x4F, 0x4D, 0x4E)], [k for k in keys if k[2] > 18.5]]
    for b in blocks:  # the dark wells the keys stand in
        r = [rect(k) for k in b]
        x0, y0 = min(q[0] for q in r) - 3, min(q[1] for q in r) - 3
        x1, y1 = max(q[0] + q[2] for q in r) + 3, max(q[1] + q[3] for q in r) + 3
        s.append(f'<rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" rx="6" fill="#4b463c"/>')
    s.append(f'<text x="{x}" y="{TOP + 17}" font-size="17" fill="#5a5345">VitaUAE <tspan fill="#c8601a">HD</tspan></text>')
    for i in range(6):  # vent slots as on the case of the A500
        s.append(f'<rect x="{right - 66 + i * 12}" y="{TOP + 2}" width="5" height="17" rx="2.5" fill="#8d8471"/>')
    return ''.join(s)


HINT_H = 20
HEIGHT = 6 * H + 2 * HINT_H
here = os.path.dirname(os.path.abspath(__file__))
with open(here + '/keyboard.svg', 'w') as f:
    f.write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{HEIGHT}" viewBox="0 0 {W} {HEIGHT}" '
            'font-family="Avenir Next, Helvetica Neue, Arial" font-weight="700" xml:space="preserve">'
            '<defs><linearGradient id="case" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ddd4be"/>'
            '<stop offset="1" stop-color="#bfb59d"/></linearGradient></defs>\n')
    for i in range(6):
        style = ('plain', 'chosen', 'held')[i % 3]
        f.write(f'<g transform="translate(0 {i * H})">' + ('' if i % 3 else case()) + '\n'.join(cap(k, style, i < 3) for k in keys) + '</g>\n')
    for i, hint in enumerate(('Antippen oder × drücken     SELECT schließt', 'Touch or press ×     SELECT closes')):
        f.write(f'<text x="1" y="{6 * H + i * HINT_H + 15}" font-size="13" font-weight="600" fill="#6b6454">{hint}</text>\n')
    f.write('</svg>\n')

with open(here + '/../keyboard_layout.h', 'w') as f:
    f.write('// Written by art/keyboard.py: code of the Amiga, row, rows, place in the picture.\n#pragma once\n\n')
    f.write(f'enum {{ KEYBOARD_W = {W}, KEYBOARD_H = {H}, HINT_X = {round(LEFT + CLUSTER * U) - 1}, HINT_Y = {TOP + 20}, HINT_W = 300, HINT_H = {HINT_H} }};\n\n')
    f.write('static const struct Key { unsigned char code, row, rows; short x, y, w, h; } keyboard_keys[] = {\n')
    for k in sorted(keys, key=lambda k: (k[1], k[2])):
        f.write('    { 0x%02X, %d, %d, %d, %d, %d, %d },\n' % ((k[0], k[1], k[4]) + rect(k)))
    f.write('};\n')
