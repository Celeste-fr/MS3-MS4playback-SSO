#!/usr/bin/env python3
"""Write the organ fixture for tst_playability::organ (PLAYABILITY.md "Organ", checks O1-O6 and K1 on organ parts):
organ-tests.mscx. 4/4, quarter = 60; every staff starts with mf. Pitches below are the KEYS (written notes); under an
F8vb clef MuseScore stores the sound, an octave lower (the generator writes the stored pitch). Y = dark yellow row,
R = red row, N = notation (teal) row, "clean" = no organ / K1 row. O-rows need pipe-organ evidence (a pedal staff or
part, a "Ped." text, the pipe-organ id or name).

Pipe Organ (keyboard.organ.pipe, staves G, F, F8vb: the pedal is staff 3)
   1  staff 2: C2                              clean (the lowest key)
   2  staff 2: B1                              Y O1 (below C2; never red: +16' is the remedy, Adler p. 480)
   3  pedal: key C2 (stored C1)                clean (the octave clef is taken off)
   4  pedal: key B1                            Y O1
   5  staff 2: four B1 eighths, half rest      Y O1 once (one row per run)
   6  staff 1: C7                              clean (top of the manual)
   7  staff 1: C#7                             Y O2
   8-9 staff 1, an 8va line in each bar: C6 | D6
                                               clean | N O3 on D6 (key in range, the line moves it past C7), no O2
  10  pedal: keys C2 D2 E2 F2 G2 F2 E2 D2 (eighths) under one 8vb line
                                               N O3 once (one row per line), no O1
  11  pedal: key G4                            clean
  12  pedal: key G#4                           Y O4
  13  rest (a whole bar of silence ends a run)
  14  pedal: eight G#4 eighths                 Y O4 once
  15  pedal: key C4                            clean (no check at the 25-note board's top)
  16  pedal: keys D3 + A3                      clean (double pedal)
  17  pedal: keys C3 E3 G3                     Y O5 (three keys, no cluster; the row names the keys, written)
  18  pedal: keys C3 D3 E3                     clean (a cluster)
  19  staff 1: C4 E4 G4 C5 E5, staff 2: C2 G2 C3, pedal key F2
                                               Y K1 (the right hand a major 10th; the pedal never joins a hand; F2, not
                                               C2: a pedal C2 would double the left hand's C2, R1's remedy row)
  20  the same with F5 on top                  R K1 (17 semitones)
  21  staff 1: C4, a Pedal line (palette "with ped and line")
                                               N O6
  22  staff 1: C4, a Pedal "with ped and asterisk" (no line, an end text)
                                               N O6
  23  staff 1: C4, staff text "Ped."           clean (no O6 from a text; the part has a pedal staff)
Organ (keyboard.organ, staves G, F, F: the generic template, plain F pedal)
   1  pedal C2 | 2 pedal B1                    clean | Y O1 (no octave clef here)
Organ 4 (keyboard.organ, staves G, G, F, F: the pedal is the lowest bass-clef staff, staff 4)
   1  staff 1: C5 E5 G5 C6, staff 3: C3 E3 G3 F4, pedal C2 + G2
                                               R K1 (staff 3 is a manual: the left hand C3-F4; it was left out before;
                                               both feet busy, so C3 cannot go to the feet)
Organ T (keyboard.organ, staves G, F, G: exactly 3 staves, the 3rd is the pedal whatever its clef)
   1  staff 1: C5 E5 G5, staff 2: C3 E3 G3, pedal (treble): E4
                                               clean (E4 joined to the hands would give a 9th+ hand)
Organ II (keyboard.organ, 2 staves: no pipe evidence)
   1  lower D2 + A3 D4, upper F4 A4 D5         clean (D2 to the feet: K1 candidate)
   2  lower B1 + A3 D4, upper F4 A4 D5         clean (no O1: no pipe evidence; B1 to the feet)
Organ M (keyboard.organ, 2 staves, "manualiter" before the first note)
   1  lower D2 + A3 D4, upper F4 A4 D5         R K1 (no feet)
Harmonium (keyboard.harmonium, 2 staves)
   1  the same                                 R K1 (no feet: a harmonium)
Organ P (keyboard.organ, 2 staves; "Ped." on the lower staff, voice 1, bar 1: feet duty, pipe evidence)
   1  lower G#4 + A4                           Y O4 on G#4 only (the lowest note of the chord is the feet's)
   2  lower B1                                 Y O1 (pipe evidence from the text)
   3  "man.", lower G#4 + A4                   clean (hands again)
   4  "Ped." again, lower C3 E3 G3, upper C4 E4 G4
                                               clean (C3 feet; E3 G3 with the hands; no O5 off a pedal staff)
   5  lower voice 1 (on feet duty) A3 C#4, voice 2 F#2; upper A4 C#5 F#5 A5
                                               clean (the sweep's case: the "Ped." sits on voice 1, the pedal line is
                                               voice 2; a lower note in another voice makes A3 only a candidate, F#2
                                               goes to the feet)
Organ S (keyboard.organ, 2 staves; staff text "Ped.: Subbass 16'")
   1  lower G#4 + A4                           clean (a registration text starts no feet duty)
Organ Q (keyboard.organ, 2 staves; a text-only Pedal start on the lower staff: MusicXML's <pedal type="start">)
   1  lower G#4 + A4                           Y O4 on G#4 (feet duty), no O6
Organ S2 (keyboard.organ, 2 staves) + Pedal (no id, 1 staff, F clef: a split pedal part right after it)
   Organ S2 1 lower B1                         Y O1 (pipe evidence from the pedal part after it)
   Pedal 1 G#4                                 Y O4
Organo (keyboard.organ, 1 staff: a continuo part)
   1  B1                                       clean (no pipe evidence)
Hammond (keyboard.organ.drawbar, 2 staves)
   1  upper C8, lower B1                       clean (no O rows on an electronic organ)
Mouth Organ (no id, 2 staves)
   1  upper C4 E4 G4 C5 F5, lower C2 G2 C3     clean (not a keyboard: no K1)
Piano 3 (keyboard.piano, staves G, F, F)
   1  staff 1: C5 E5 G5 C6, staff 3: C3 E3 G3 F4
                                               clean (a piano's third staff stays out of K1: unchanged)
The critic's review (2026-12-23):
Organ X (keyboard.organ.pipe, staves G, F, F)
   1  staff 1 A4, staff 2 A1 + E3, pedal resting
                                               Y O1 on A1, no K1 (S2: the lowest manual staff's bass may go to the
                                               feet on every organ part)
   2  staff 1 A4 D5 F#5 A5 D6, staff 2 D3, pedal D2 + D3
                                               Y K1 "leave out the D3 the pedal doubles" (not red: the pedal doubles it)
   4-5 staff 2 B1 tied across the barline      Y O1 once (bar 4); the tied B1 keeps the first note's range flags
   7  staff 2 grace B1 before C2               Y O1 on the grace note
   9  pedal C3 E3 G3 twice (halves)            Y O5 once (one row per run)
  10  staff 1 C5 E5 G5, staff 2 C4 E4 G4 shown on staff 1 (cross-staff)
                                               clean
Organ R (keyboard.organ, 2 staves): "Ped." + lower C3 in bar 1, two bars rest, lower G#4 + A4 in bar 4
                                               clean (a rest longer than a bar ends feet duty)
Organ MP (keyboard.organ, 2 staves): "Manualiter" at the start (bar 1 as Organ M), "Ped." in bar 2, "man." in bar 3,
   "pedaliter" in bar 4; lower G#4 + A4 in bars 2-4
                                               R K1 bar 1; Y O4 on G#4 in bars 2 and 4 (S3: a later "Ped." ends
                                               "manualiter"; "pedaliter" is the feet's entry)
Organ U (keyboard.organ, 2 staves): "Ped." attached to the upper staff; upper C5 E5, lower G#4 + A4
                                               Y O4 on G#4 (S6: the duty goes to the lowest staff), not on C5
Organ V (keyboard.organ, 2 staves) + Organ Pedal (brass.tuba, 1 staff: a split pedal part exported with a tuba id)
   Organ Pedal 1  A1 then Db1 (halves)         Y O1 once; no tuba row (S1: no brass / wind / bowed checks on organ parts)
Organ W (keyboard.organ.pipe, 2 staves): lower B1 in bars 1 and 2
                                               Y O1 once; the test changes the instrument to a piano at bar 2: then only
                                               bar 1 (S5: O checks only while the organ is in force)
The second critic round (2026-12-23):
Organ Z (keyboard.organ, staves G, F, F): bars 1-2 upper C5 E5 G5, lower C3 E3 G3, pedal C2; "senza vibrato" in bars 1
   and 2 on the upper staff     a technique row in bar 2 (N5: kept on organ parts); no K1, also after the test changes
                                the instrument to a rotary organ at bar 2 (N1: the pedal staff stays the feet's)
Organ Y (keyboard.organ.pipe, staves G, F, F8vb)
   1  upper A4 D5 F#5 A5 D6, lower D3, pedal key D3 (stored D2)
                                               Y K1 "leave out the D3 the pedal doubles" (N3a: keys under the F8vb clef;
                                               N3b: one pedal note, D3 is still no feet candidate)
   2  pedal C2 + G2 held (whole); beat 3: upper C5 E5 G5 C6, lower C3 E3 G3 F4
                                               R K1 (N2: the held pedal notes take both feet, C3 cannot go to them)
   3  upper A4 D5 F#5 A5 D6, lower D3 + E3, pedal key D3
                                               Y K1 "leave out the D3" (R1: without the doubled D3, E3 may still go to
                                               the feet)
Organ Rec (wind.flutes.recorder.alto: a name that says organ), 1 staff: D4
                                               no recorder row (organSkip); Alto Recorder (the same id) D4: its rows
Organ 2 (strings.violin: an export that named the instrument "Violin"), 1 staff: D3 + F#3
                                               no row from a bowed check (N7: the name says organ)
Organ T2 (keyboard.organ, 2 staves) + Pédale (brass.tuba, treble clef): C4 on the pedal
                                               no clef row (N5: no tuba clef rule on an organ part)
Run: python3 tools/playability/gen_organ_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
DIR = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability')
STEP = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
TPC = {'F': 13, 'C': 14, 'G': 15, 'D': 16, 'A': 17, 'E': 18, 'B': 19}
FULL = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
HALF_REST = '<Rest><durationType>half</durationType></Rest>'
BARS = 23


def parse(name):
    step, acc, octave = name[0], name[1:-1], int(name[-1])
    alter = {'': 0, '#': 1, 'b': -1}[acc]
    return 12 * (octave + 1) + STEP[step] + alter, TPC[step] + 7 * alter


def note(name, shift=0):
    pitch, tpc = parse(name)
    return '<Note><pitch>%d</pitch><tpc>%d</tpc></Note>' % (pitch + shift, tpc)


def chord(dur, names, shift=0, pre=''):
    return '<Chord>%s<durationType>%s</durationType>%s</Chord>' % (pre, dur, ''.join(note(n, shift) for n in names.split()))


def h(names, shift=0, pre=''):
    return chord('half', names, shift, pre)


TIE_START = '<Spanner type="Tie"><Tie></Tie><next><location><measures>1</measures></location></next></Spanner>'
TIE_END = '<Spanner type="Tie"><prev><location><measures>-1</measures></location></prev></Spanner>'


def tied(name, extra):
    pitch, tpc = parse(name)
    return ('<Chord><durationType>whole</durationType><Note>%s<pitch>%d</pitch><tpc>%d</tpc></Note></Chord>'
            % (extra, pitch, tpc))


GRACE_B1 = '<Chord><acciaccatura/><durationType>eighth</durationType>%s</Chord>' % note('B1')


def w(names, shift=0, pre=''):
    return chord('whole', names, shift, pre)


def e(names, shift=0, pre=''):
    return chord('eighth', names, shift, pre)


def text(t):
    return '<StaffText><text>%s</text></StaffText>' % t


def dyn(d):
    return '<Dynamic><subtype>%s</subtype></Dynamic>' % d


TEMPO = '<Tempo><tempo>1</tempo><followText>1</followText><text><sym>metNoteQuarterUp</sym> = 60</text></Tempo>'
P8 = -12        # stored pitch under an F8vb clef: the key an octave down


def head(clef, tempo_mark):
    return ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>' % (clef, clef)
            + '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
            + (TEMPO if tempo_mark else '') + dyn('mf'))


def staff(bars, clef, tempo_mark=False, voice2=None):
    out = []
    for b in range(1, BARS + 1):
        v = bars.get(b, FULL)
        v2 = (voice2 or {}).get(b)
        out.append('<Measure><voice>%s%s</voice>%s</Measure>' % (head(clef, tempo_mark) if b == 1 else '', v,
                                                                 '<voice>%s</voice>' % v2 if v2 else ''))
    return out


def part(name, iid, clefs, program=19):
    st = ''.join('<Staff id="%d"><StaffType group="pitched"><name>stdNormal</name></StaffType><defaultClef>%s</defaultClef>'
                 '</Staff>' % (i + 1, c) for i, c in enumerate(clefs))
    idx = '<instrumentId>%s</instrumentId>' % iid if iid else ''
    return ('<Part>%s<trackName>%s</trackName><Instrument><longName>%s</longName><trackName>%s</trackName>%s'
            '<Channel><program value="%d"/></Channel></Instrument></Part>' % (st, name, name, name, idx, program))


def spanner(kind, body, measures):
    return ('<Spanner type="%s"><%s>%s</%s><next><location><measures>%d</measures></location></next></Spanner>'
            % (kind, kind, body, kind, measures))


def spanner_end(kind, measures):
    return '<Spanner type="%s"><prev><location><measures>%d</measures></location></prev></Spanner>' % (kind, -measures)


PED = '&lt;sym&gt;keyboardPedalPed&lt;/sym&gt;'
UP = '&lt;sym&gt;keyboardPedalUp&lt;/sym&gt;'
PEDAL_LINE = spanner('Pedal', '<beginText>%s</beginText><endHookType>1</endHookType>' % PED, 1)
PEDAL_STAR = spanner('Pedal', '<beginText>%s</beginText><endText>%s</endText><lineVisible>0</lineVisible>' % (PED, UP), 1)
PEDAL_TEXT_ONLY = spanner('Pedal', '<beginText>%s</beginText><lineVisible>0</lineVisible><endHookType>0</endHookType>'
                          '<beginHookType>0</beginHookType>' % PED, 1)
PEDAL_END = spanner_end('Pedal', 1)
OTTAVA_8VA = spanner('Ottava', '<subtype>8va</subtype>', 1)
OTTAVA_8VA_END = spanner_end('Ottava', 1)
OTTAVA_8VB = spanner('Ottava', '<subtype>8vb</subtype>', 1)
OTTAVA_8VB_END = spanner_end('Ottava', 1)

WIDE = 'C4 E4 G4 C5 E5'
WIDER = 'C4 E4 G4 C5 F5'
pipe1 = {6: w('C7'), 7: w('C#7'), 8: OTTAVA_8VA + w('C6'), 9: OTTAVA_8VA_END + OTTAVA_8VA + w('D6'), 10: OTTAVA_8VA_END + FULL,
         19: w(WIDE), 20: w(WIDER), 21: PEDAL_LINE + w('C4'), 22: PEDAL_END + PEDAL_STAR + w('C4'),
         23: PEDAL_END + text('Ped.') + w('C4')}
pipe2 = {1: w('C2'), 2: w('B1'), 5: ''.join(e('B1') for _ in range(4)) + HALF_REST, 19: w('C2 G2 C3'), 20: w('C2 G2 C3')}
pedal_run = ''.join(e(n, P8) for n in 'C2 D2 E2 F2 G2 F2 E2 D2'.split())
pipe3 = {3: w('C2', P8), 4: w('B1', P8), 10: OTTAVA_8VB + pedal_run, 11: OTTAVA_8VB_END + w('G4', P8), 12: w('G#4', P8),
         14: ''.join(e('G#4', P8) for _ in range(8)), 15: w('C4', P8), 16: w('D3 A3', P8), 17: w('C3 E3 G3', P8),
         18: w('C3 D3 E3', P8), 19: w('F2', P8), 20: w('F2', P8)}

KUP, KLO = 'F4 A4 D5', 'D2 A3 D4'
parts = [
    part('Pipe Organ', 'keyboard.organ.pipe', ['G', 'F', 'F8vb']),
    part('Organ', 'keyboard.organ', ['G', 'F', 'F']),
    part('Organ 4', 'keyboard.organ', ['G', 'G', 'F', 'F']),
    part('Organ T', 'keyboard.organ', ['G', 'F', 'G']),
    part('Organ II', 'keyboard.organ', ['G', 'F']),
    part('Organ M', 'keyboard.organ', ['G', 'F']),
    part('Harmonium', 'keyboard.harmonium', ['G', 'F'], 20),
    part('Organ P', 'keyboard.organ', ['G', 'F']),
    part('Organ S', 'keyboard.organ', ['G', 'F']),
    part('Organ Q', 'keyboard.organ', ['G', 'F']),
    part('Organ S2', 'keyboard.organ', ['G', 'F']),
    part('Pedal', '', ['F']),
    part('Organo', 'keyboard.organ', ['F']),
    part('Hammond', 'keyboard.organ.drawbar', ['G', 'F'], 16),
    part('Mouth Organ', '', ['G', 'F'], 22),
    part('Piano 3', 'keyboard.piano', ['G', 'F', 'F'], 0),
    part('Organ X', 'keyboard.organ.pipe', ['G', 'F', 'F']),
    part('Organ R', 'keyboard.organ', ['G', 'F']),
    part('Organ MP', 'keyboard.organ', ['G', 'F']),
    part('Organ U', 'keyboard.organ', ['G', 'F']),
    part('Organ V', 'keyboard.organ', ['G', 'F']),
    part('Organ Pedal', 'brass.tuba', ['F'], 58),
    part('Organ W', 'keyboard.organ.pipe', ['G', 'F']),
    part('Organ Z', 'keyboard.organ', ['G', 'F', 'F']),
    part('Organ Y', 'keyboard.organ.pipe', ['G', 'F', 'F8vb']),
    part('Organ 2', 'strings.violin', ['F'], 40),
    part('Organ T2', 'keyboard.organ', ['G', 'F']),
    part(u'P\u00e9dale', 'brass.tuba', ['G'], 58),
    part('Organ Rec', 'wind.flutes.recorder.alto', ['G'], 74),
    part('Alto Recorder', 'wind.flutes.recorder.alto', ['G'], 74),
]
staves = [
    staff(pipe1, 'G', True), staff(pipe2, 'F'), staff(pipe3, 'F8vb'),
    staff({}, 'G'), staff({}, 'F'), staff({1: w('C2'), 2: w('B1')}, 'F'),
    staff({1: w('C5 E5 G5 C6')}, 'G'), staff({}, 'G'), staff({1: w('C3 E3 G3 F4')}, 'F'), staff({1: w('C2 G2')}, 'F'),
    staff({1: w('C5 E5 G5')}, 'G'), staff({1: w('C3 E3 G3')}, 'F'), staff({1: w('E4')}, 'G'),
    staff({1: w(KUP), 2: w(KUP)}, 'G'), staff({1: w(KLO), 2: w('B1 A3 D4')}, 'F'),
    staff({1: w(KUP)}, 'G'), staff({1: text('manualiter') + w(KLO)}, 'F'),
    staff({1: w(KUP)}, 'G'), staff({1: w(KLO)}, 'F'),
    staff({4: w('C4 E4 G4'), 5: w('A4 C#5 F#5 A5')}, 'G'),
    staff({1: text('Ped.') + w('G#4 A4'), 2: w('B1'), 3: text('man.') + w('G#4 A4'), 4: text('Ped.') + w('C3 E3 G3'),
           5: w('A3 C#4')}, 'F', voice2={5: w('F#2')}),
    staff({}, 'G'), staff({1: text("Ped.: Subbass 16'") + w('G#4 A4')}, 'F'),
    staff({}, 'G'), staff({1: PEDAL_TEXT_ONLY + w('G#4 A4'), 2: PEDAL_END + FULL}, 'F'),
    staff({}, 'G'), staff({1: w('B1')}, 'F'),
    staff({1: w('G#4')}, 'F'),
    staff({1: w('B1')}, 'F'),
    staff({1: w('C8')}, 'G'), staff({1: w('B1')}, 'F'),
    staff({1: w(WIDER)}, 'G'), staff({1: w('C2 G2 C3')}, 'F'),
    staff({1: w('C5 E5 G5 C6')}, 'G'), staff({}, 'F'), staff({1: w('C3 E3 G3 F4')}, 'F'),
    # Organ X
    staff({1: w('A4'), 2: w('A4 D5 F#5 A5 D6'), 10: w('C5 E5 G5')}, 'G'),
    staff({1: w('A1 E3'), 2: w('D3'), 4: tied('B1', TIE_START), 5: tied('B1', TIE_END), 7: GRACE_B1 + w('C2'),
           10: w('C4 E4 G4', pre='<staffMove>-1</staffMove>')}, 'F'),
    staff({2: w('D2 D3'), 9: h('C3 E3 G3') + h('C3 E3 G3')}, 'F'),
    # Organ R
    staff({}, 'G'), staff({1: text('Ped.') + w('C3'), 4: w('G#4 A4')}, 'F'),
    # Organ MP
    staff({1: w(KUP)}, 'G'),
    staff({1: text('Manualiter') + w(KLO), 2: text('Ped.') + w('G#4 A4'), 3: text('man.') + w('G#4 A4'),
           4: text('pedaliter') + w('G#4 A4')}, 'F'),
    # Organ U
    staff({1: text('Ped.') + w('C5 E5')}, 'G'), staff({1: w('G#4 A4')}, 'F'),
    # Organ V + Organ Pedal
    staff({1: w('C5')}, 'G'), staff({}, 'F'),
    staff({1: h('A1') + h('Db1')}, 'F'),
    # Organ W
    staff({}, 'G'), staff({1: w('B1'), 2: w('B1')}, 'F'),
    # Organ Z
    staff({1: text('senza vibrato') + w('C5 E5 G5'), 2: text('senza vibrato') + w('C5 E5 G5')}, 'G'),
    staff({1: w('C3 E3 G3'), 2: w('C3 E3 G3')}, 'F'), staff({1: w('C2'), 2: w('C2')}, 'F'),
    # Organ Y
    staff({1: w('A4 D5 F#5 A5 D6'), 2: HALF_REST + h('C5 E5 G5 C6'), 3: w('A4 D5 F#5 A5 D6')}, 'G'),
    staff({1: w('D3'), 2: HALF_REST + h('C3 E3 G3 F4'), 3: w('D3 E3')}, 'F'),
    staff({1: w('D3', P8), 2: w('C2 G2', P8), 3: w('D3', P8)}, 'F8vb'),
    # Organ 2
    staff({1: w('D3 F#3')}, 'F'),
    # Organ T2 + Pedale
    staff({}, 'G'), staff({}, 'F'), staff({1: w('C4')}, 'G'),
    # Organ Rec, Alto Recorder
    staff({1: w('D4')}, 'G'), staff({1: w('D4')}, 'G'),
]
body = ''.join('<Staff id="%d">%s</Staff>\n' % (i + 1, ''.join(bars)) for i, bars in enumerate(staves))
with open(os.path.join(DIR, 'organ-tests.mscx'), 'w', encoding='utf-8') as f:
    f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n<programVersion>3.6.2</programVersion>\n'
            '<Score>\n<Division>480</Division>\n' + ''.join(parts) + '\n' + body + '</Score>\n</museScore>\n')
print('wrote organ-tests.mscx')
