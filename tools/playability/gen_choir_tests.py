#!/usr/bin/env python3
"""Write mtest/libmscore/playability/choir-tests.mscx: R6 choir ranges for tst_playability::choirRange.
Each staff, 4/4, whole notes at SOUNDING pitch: bar 1 the lowest note in its chorus range, bar 2 one semitone below
(W), bar 3 the highest in range, bar 4 one semitone above (W). Ranges in playabilityrules.h (R6_RANGES).
  Sopranos (voice.soprano)   Bb3 | A3 W | A5 | B5 W
  Soprano (solo, same notes) never marked (not a choir part)
  Tenors (voice.tenor)       Bb2 | A2 W | A4 | Bb4 W
  Basses (voice.bass)        D2 | C#2 W | D4 | Eb4 W
  Choir Alto (voice.alto)    F#3 | F3 W | D5 | Eb5 W
Run: python3 tools/playability/gen_choir_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability', 'choir-tests.mscx')
# name, id, clef, [(pitch, tpc) x 4]
STAVES = [
    ('Sopranos', 'voice.soprano', 'G', [(58, 12), (57, 17), (81, 17), (83, 19)]),
    ('Soprano', 'voice.soprano', 'G', [(58, 12), (57, 17), (81, 17), (83, 19)]),
    ('Tenors', 'voice.tenor', 'G8vb', [(46, 12), (45, 17), (69, 17), (70, 12)]),
    ('Basses', 'voice.bass', 'F', [(38, 16), (37, 21), (62, 16), (63, 11)]),
    ('Choir Alto', 'voice.alto', 'G', [(54, 20), (53, 13), (74, 16), (75, 11)]),
]


def staff(i, clef, notes):
    out = ''
    for k, (p, t) in enumerate(notes):
        head = ''
        if k == 0:
            head = ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>'
                    '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
                    '<Dynamic><subtype>mf</subtype></Dynamic>' % (clef, clef))
        out += ('<Measure><voice>%s<Chord><durationType>whole</durationType><Note><pitch>%d</pitch><tpc>%d</tpc>'
                '</Note></Chord></voice></Measure>' % (head, p, t))
    return '<Staff id="%d">%s</Staff>' % (i, out)


parts = ''.join(
    '<Part><Staff id="%d"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff>'
    '<trackName>%s</trackName><Instrument><longName>%s</longName><trackName>%s</trackName>'
    '<instrumentId>%s</instrumentId><clef>%s</clef><Channel><program value="52"/></Channel></Instrument></Part>'
    % (i + 1, n, n, n, iid, c) for i, (n, iid, c, notes) in enumerate(STAVES))
body = ''.join(staff(i + 1, c, notes) for i, (n, iid, c, notes) in enumerate(STAVES))
open(OUT, 'w').write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n'
                     '<programVersion>3.6.2</programVersion>\n<Score>\n<Division>480</Division>\n'
                     + parts + '\n' + body + '\n</Score>\n</museScore>\n')
print('wrote', os.path.relpath(OUT))

# ---------------------------------------------------------------------------------------------------------------------
# choir-shared-tests.mscx: shared choir staves, grace notes, accented names (gaps-plan-v2: G-CH1, G-CH1b, G-CH2, G-GR1,
# G-NAME, G-R5V) for tst_playability::choirShared. 4/4, whole notes at SOUNDING pitch, every staff mf.
# A bar is (voice 1, voice 2): a note name, a list (a chord in one track), 'R' a visible whole rest, 'H' an invisible
# one, None (voice 2 absent). A note name may carry grace notes: ('A5', ['B5']) = grace B5 before A5; '~B5' a hidden
# note. W = a choirRange row and its note marked.
#   Sopranos/Altos (voice.soprano)  1 A5/D5 · 2 B5/D5 B5 W · 3 A5/Eb5 Eb5 W (alto top D5) · 4 A3/F#3 A3 W (upper voice,
#                                   below Bb3, though inside the alto range) · 5 {G5,E5}/C5 · 6 {A5,F5}/R · 7 Eb5/- (union)
#                                   · 8 B5/- W (outside both) · 9 R/Eb5 W · 10 C5/E5 crossing: E5 W · 11 Eb5/H (union)
#   Tenors/Basses (voice.tenor, F)  1 Bb2/D2 · 2 A2/D2 A2 W · 3 A4/D4 · 4 Bb4/D4 Bb4 W · 5 A4/Eb4 Eb4 W · 6 F4/C#2 C#2 W
#   no rows (bars 1-3 = B5/D5, A5/Eb5, A3/F#3): Soprano/Alto (singular), "Sopranos, Altos, Tenors", Sopranos/Tenors,
#                                   Altos/Basses (voice.soprano), Altos/Sopranos (voice.alto)
#   Altos/Contraltos (voice.alto)   1 Eb5/D5: Eb5 W
#   Coro: Soprani / Alti (voice.soprano)  1 A5/Eb5: Eb5 W
#   Chorus (voice.soprano)          1-2 SATB in voices 1-4 (B4 G4 D4 G3) · 3-4 D3 alone: skipped whole (G-CH1b)
#   Choir (voice.soprano)           1 B5 W (one line: R6 as before)
#   Sopranos (voice.soprano)        1 grace B5 + A5: grace W · 2 grace G5 + A5 · 3 grace A3 + Bb3 (1 semitone: scoop)
#                                   · 4 grace Ab3 + Bb3 (2) · 5 grace G3 + Bb3 W (3) · 6 hidden grace B5 + A5
#   Soprano (solo)                  1 grace B5 + A5 (not a choir part)
#   Sopranos / Altos (voice.soprano)  1 A5 / grace Eb5 + D5: grace W (the lower voice's range)
#   Ténors, 1.ers TÉNORS. (voice.tenor)  1 Bb4 W
# R5 (vocal tessitura) staves:
#   TENOR\nLEAD (voice.tenor)       1-2 A4 / D4: skipped (multi-part name) · Tenors 2 (voice.tenor): the same, a row (50 %)
#   BARI\nBASS (voice.bass)         1-2 C4 / D3: skipped (today a row, 50 %)
#   Tenor\nI, Soprano\nsolo, Sopranos I, II: one part each, R5 runs: A4 A4 A4 C4 / A5 A5 A5 C5 / A5 A5 A5 C5: rows
#   Soprani/Alti (voice.soprano)    1-4 C5 / G4: both voices inside their bands, clean
#   Sopranos + Altos (voice.soprano)  1-4 C5 / A3 B3 A3 G4: the altos 25 % inside: rows on A3 B3 A3 (alto centre G4)
#   Soprano 4 (voice.soprano)       1-4 C5 / hidden C6: clean (G-R5V; the hidden notes counted before)
# Critic fixes (2026-12-23):
#   Tenori/Bassi (voice.tenor, F)   1-3 F2 alone (both voices, outside both R5 bands: counted for neither) · 4 D4 / D3:
#                                   no R5 row (before: a tenor row and a bass row on each F2)
#   Soprani/Contralti (voice.soprano)  1 A3 / hidden F#3: the hidden chord is no partner line, so A3 counts for both
#                                   voices (inside the alto range): no R6 row
#   Alti/Contralti (voice.alto)     1-4 A3 B3 A3 G4: one voice, R5 runs: rows on A3 B3 A3 (alto centre G4)
SHARED_OUT = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability', 'choir-shared-tests.mscx')
STEP = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
TPCS = {'F': 13, 'C': 14, 'G': 15, 'D': 16, 'A': 17, 'E': 18, 'B': 19}
SATB = (['B4'], ['G4'], ['D4'], ['G3'])
SHARED = [
    ('Sopranos/Altos', 'voice.soprano', 'G', [('A5', 'D5'), ('B5', 'D5'), ('A5', 'Eb5'), ('A3', 'F#3'), (['G5', 'E5'], 'C5'),
                                               (['A5', 'F5'], 'R'), ('Eb5', None), ('B5', None), ('R', 'Eb5'), ('C5', 'E5'),
                                               ('Eb5', 'H')]),
    ('Tenors/Basses', 'voice.tenor', 'F', [('Bb2', 'D2'), ('A2', 'D2'), ('A4', 'D4'), ('Bb4', 'D4'), ('A4', 'Eb4'), ('F4', 'C#2')]),
    ('Soprano/Alto', 'voice.soprano', 'G', [('B5', 'D5'), ('A5', 'Eb5'), ('A3', 'F#3')]),
    ('Sopranos, Altos, Tenors', 'voice.soprano', 'G', [('B5', 'D5'), ('A5', 'Eb5'), ('A3', 'F#3')]),
    ('Sopranos/Tenors', 'voice.soprano', 'G', [('B5', 'D5'), ('A5', 'Eb5'), ('A3', 'F#3')]),
    ('Altos/Basses', 'voice.soprano', 'G', [('B5', 'D5'), ('A5', 'Eb5'), ('A3', 'F#3')]),
    ('Altos/Sopranos', 'voice.alto', 'G', [('B5', 'D5'), ('A5', 'Eb5'), ('A3', 'F#3')]),
    ('Altos/Contraltos', 'voice.alto', 'G', [('Eb5', 'D5')]),
    ('Coro: Soprani / Alti', 'voice.soprano', 'G', [('A5', 'Eb5')]),
    ('Chorus', 'voice.soprano', 'G', [SATB, SATB, ('D3', None), ('D3', None)]),
    ('Choir', 'voice.soprano', 'G', [('B5', None)]),
    ('Sopranos', 'voice.soprano', 'G', [(('A5', ['B5']), None), (('A5', ['G5']), None), (('Bb3', ['A3']), None),
                                         (('Bb3', ['Ab3']), None), (('Bb3', ['G3']), None), (('A5', ['~B5']), None)]),
    ('Soprano', 'voice.soprano', 'G', [(('A5', ['B5']), None)]),
    ('Sopranos / Altos', 'voice.soprano', 'G', [('A5', ('D5', ['Eb5']))]),
    ('Ténors', 'voice.tenor', 'G8vb', [('Bb4', None)]),
    ('1.ers TÉNORS.', 'voice.tenor', 'G8vb', [('Bb4', None)]),
    ('TENOR\nLEAD', 'voice.tenor', 'G8vb', [('A4', 'D4'), ('A4', 'D4')]),
    ('Tenors 2', 'voice.tenor', 'G8vb', [('A4', 'D4'), ('A4', 'D4')]),
    ('BARI\nBASS', 'voice.bass', 'F', [('C4', 'D3'), ('C4', 'D3')]),
    ('Tenor\nI', 'voice.tenor', 'G8vb', [('A4', None), ('A4', None), ('A4', None), ('C4', None)]),
    ('Soprano\nsolo', 'voice.soprano', 'G', [('A5', None), ('A5', None), ('A5', None), ('C5', None)]),
    ('Sopranos I, II', 'voice.soprano', 'G', [('A5', None), ('A5', None), ('A5', None), ('C5', None)]),
    ('Soprani/Alti', 'voice.soprano', 'G', [('C5', 'G4')] * 4),
    ('Sopranos + Altos', 'voice.soprano', 'G', [('C5', 'A3'), ('C5', 'B3'), ('C5', 'A3'), ('C5', 'G4')]),
    ('Soprano 4', 'voice.soprano', 'G', [('C5', '~C6')] * 4),
    ('Tenori/Bassi', 'voice.tenor', 'F', [('F2', None), ('F2', None), ('F2', None), ('D4', 'D3')]),
    ('Soprani/Contralti', 'voice.soprano', 'G', [('A3', '~F#3')]),
    ('Alti/Contralti', 'voice.alto', 'G', [('A3', None), ('B3', None), ('A3', None), ('G4', None)]),
]


def parse(name):
    step, acc, octave = name[0], name[1:-1], int(name[-1])
    alter = {'': 0, '#': 1, 'b': -1}[acc]
    return 12 * (octave + 1) + STEP[step] + alter, TPCS[step] + 7 * alter


def snote(name):
    hidden = name.startswith('~')
    pitch, tpc = parse(name.lstrip('~'))
    return '<Note>%s<pitch>%d</pitch><tpc>%d</tpc></Note>' % ('<visible>0</visible>' if hidden else '', pitch, tpc)


def event(ev):
    if ev == 'R':
        return '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
    if ev == 'H':
        return '<Rest><visible>0</visible><durationType>measure</durationType><duration>4/4</duration></Rest>'
    graces = []
    if isinstance(ev, tuple):
        ev, graces = ev
    names = ev if isinstance(ev, list) else [ev]
    out = ''.join('<Chord><durationType>eighth</durationType><acciaccatura/>%s</Chord>' % snote(g) for g in graces)
    return out + '<Chord><durationType>whole</durationType>%s</Chord>' % ''.join(snote(n) for n in names)


def shared_staff(i, clef, bars):
    out = ''
    for k, bar in enumerate(bars):
        head = ''
        if k == 0:
            head = ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>'
                    '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
                    '<Dynamic><subtype>mf</subtype></Dynamic>' % (clef, clef))
        voices = [head + event(bar[0])] + [event(v) for v in bar[1:] if v is not None]
        out += '<Measure>%s</Measure>' % ''.join('<voice>%s</voice>' % v for v in voices)
    return '<Staff id="%d">%s</Staff>' % (i, out)


def esc(t):
    return t.replace('&', '&amp;').replace('<', '&lt;')


shared_bars = max(len(b) for _, _, _, b in SHARED)
padded = [(n, iid, c, b + [('R', None)] * (shared_bars - len(b))) for n, iid, c, b in SHARED]
parts = ''.join(
    '<Part><Staff id="%d"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff>'
    '<trackName>%s</trackName><Instrument><longName>%s</longName><trackName>%s</trackName>'
    '<instrumentId>%s</instrumentId><clef>%s</clef><Channel><program value="52"/></Channel></Instrument></Part>'
    % (i + 1, esc(n), esc(n), esc(n), iid, c) for i, (n, iid, c, b) in enumerate(padded))
body = ''.join(shared_staff(i + 1, c, b) for i, (n, iid, c, b) in enumerate(padded))
open(SHARED_OUT, 'w').write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n'
                            '<programVersion>3.6.2</programVersion>\n<Score>\n<Division>480</Division>\n'
                            + parts + '\n' + body + '\n</Score>\n</museScore>\n')
print('wrote', os.path.relpath(SHARED_OUT))
