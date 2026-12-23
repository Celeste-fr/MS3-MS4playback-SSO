#!/usr/bin/env python3
"""Write the plucked fixtures for tst_playability::plucked (PLAYABILITY.md "Mandolin, banjo, ukulele", checks P1-P7, and
the guitar's slash-note fix F-b): plucked-tests.mscx, plucked-single.mscx, plucked-import.musicxml. 4/4, quarter = 60;
every staff starts with mf. Pitches are SOUNDING (as MuseScore keeps them). R = red row, Y = dark yellow, "clean" = no
plucked row. "(gated)" = expected only while the gate is on (P4 for banjo / ukulele, P5: shipped after a clean sweep,
frettedTopShipped / mandolinReachShipped). A tuning is STATED when the String Data differs from every template of the
id, a tuning text is in force, or a TAB partner gave it.

plucked-tests.mscx
  Mandolin (pluck.mandolin, String Data G3 D4 A4 E5: the template, not stated)
     1  G3 D4 A4 E5                          clean
     2  G3 D4 A4 E5 B5                       R P1 (five pitches, four courses)
     3  G3 + A3                              R P2 (both only on the G course; settled)
     4  G3 + D4                              clean
     5  F#3                                  Y P3 (not stated)
     6  A6 | 7 B6                            clean | Y P4 (above A6)
     8  rest
     9  sixteen C7 sixteenths (tremolo)      Y P4 once
    10  G4 whole, tremolo r32                clean (P7: no row)
    11  D4 + B4 whole, tremolo r32           clean
    12  A4 <-> E5 two-note tremolo           clean
    13  A3 + F#5 | B3 + D5 (halves)          clean (P5: non-neighbouring courses)
    14  D4 G4 B4 G5 | A3 + C#6 (halves)      clean
    15  G#3 D#4 A#4 C6                       Y P5 (frets 1-1-1-8, the E course 7 frets from its neighbour)
    16  G#3 A#4 B4                           Y P5 (every assignment 7+ frets between neighbours)
    17  E6 diamond                           clean (harmonic heads are left out)
    18  G3 D4 A4 E5 B5 with slash heads      clean (slash notes are left out)
    19  G3 D4 A4 E5 B5, every note play off  clean (MuseScore's slash notation: play off)
    20  G3 D4 A4 E5 B5 rolled                Y P1
  Mandolins (plural: a section)  1 five pitches  Y P1
  Mandolin I + Mandolin II + Mandola (pluck.mandola) in a score with other mandolins: Mandolin I 1 five pitches  Y P1
  Mandolin S (String Data F#3 D4 A4 E5: stated)  1 E3  R P3;  2 F#3 + G3  R P2
  Mandolin 8 (text "scord. G G D D A A E Eb" at bar 1: the pairs apart)  2 five pitches  Y P1 (limit 8, above 4 dark yellow)
  5-string Banjo (pluck.banjo, String Data G4 D3 G3 B3 D4)
     1  D3 G3 B3 D4 G4                       clean (open G)
     2  D3 G3 B3 D4 G4 A4                    R P1 (six pitches on a 5-string)
     3  D3 + D#3                             Y P2 (both need string IV; the score states no tuning)
     4  C3                                   Y P3
     5  A5 | 6 A#5                           clean | Y P4 (gated: G4 + a major 9th = A5)
     7  eight B5 eighths                     Y P4 once (gated)
     8  text "plectrum", D3 G3 B3 D4 G4      Y P6 (five notes need string V)
     9  text "fingers", the same             clean
  Banjo (pluck.banjo, no "5-string" in the name)  1 six pitches  Y P1
  Banjo S (String Data G4 C3 G3 B3 D4: stated)  1 C3 + C#3  R P2
  Banjo T (notation, no String Data) + Banjo T (TAB, String Data at written pitch G5 D4 G4 B4 D5): the window brings
     the TAB's strings down an octave, stated  1 open G clean, 2 C3 R P3
  Tenor Banjo (pluck.banjo.tenor, C3 G3 D4 A4)  1 C3 G3 D4 A4 E5  R P1;  2 C3 G3 D4 A4 clean;  3 B5 clean;  4 C6 Y P4 (gated)
  Tenor Banjo 2 (pluck.banjo.tenor, String Data G2 D3 A3 E4: the Irish template by its strings, not stated)
     1  G2 + G#2  Y P2;  2 F#5 clean;  3 G5 Y P4 (gated)
  Ukulele (pluck.ukulele, G4 C4 E4 A4)
     1  G4 C4 E4 A4 clean (re-entrant order kept);  2 C4 + D4  Y P2;  3 C4 E4 G4 A4 C5  R P1;  4 B3  Y P3;
     5  A5 clean;  6 A#5 Y P4 (gated)
  Ukulele Low (pluck.ukulele, String Data G3 C4 E4 A4: the low-G template, not stated)  1 B3 clean;  2 F#3 Y P3
  Ukulele X (pluck.ukulele, String Data G3 C4 E4 A4, text "Tuning: G C E A")  1 F#3 R P3 (stated)
  Baritone Ukulele (pluck.ukulele.tenor, D3 G3 B3 E4)  1 A#5 clean;  2 B5 Y P4 (gated)
  Baritone Ukulele 2 (pluck.ukulele.tenor with the tenor ukulele's strings, as an import leaves it)  1 D3 clean (no P3)
  Mandola (pluck.mandola), Octave Mandolin (pluck.mandolin.octave), Banjolele, 8-string Ukulele (pluck.ukulele), Lute,
  Cello Banjo (pluck.banjo: tuned an octave lower, the sweep's red false alarm):
     1  C2 + G3 C4 E4 A4 D5                  no plucked rows (out of scope)
  Guitar (pluck.guitar.nylon-string)  1 seven slash notes clean;  2 seven notes play off clean;  3 seven notes R G1 (F-b)
plucked-single.mscx: Mandolin I + Guitar (no mandolin orchestra): 1 five pitches  R P1
plucked-extra.mscx (the critic's review, 2026-12-23): a system text "Tuning: G C E A" at bar 1 (a ukulele's tuning)
  Mandolin (pluck.mandolin, G3 D4 A4 E5)
     1  G3 D4 A4 E5 clean;  2 F#3  Y P3 (S4: the system text names no instrument and the score has a 4-string ukulele
        too, so the mandolin's tuning is not stated: dark yellow, not red);  3 B6  Y P4;  4-5 rest;  6 B6  Y P4 again
        (a rest longer than a bar ends P4's run);  7 B6 (no row);  8 G3 clean
  Ukulele (pluck.ukulele, G4 C4 E4 A4)  1 G4 C4 E4 A4 clean
  Banjo (pluck.banjo, G4 D3 G3 B3 D4)  1 D3 + D#3 twice (halves), 2 D3 + D#3  Y P2 once (one row per run of the same
     pitches);  3 four C3 eighths, half rest  Y P3 once
  Mandolin C (pluck.mandolin): 1 D3  Y P3; the test changes the instrument to a baritone ukulele (D3 G3 B3 E4) at
     bar 2: 2 D3 clean (S5: the kind and template of the instrument in force)
plucked-extra2.mscx (the second critic round, N4): a system text "③=F#" at bar 1; Mandolin + 5-string Banjo (no other
  4-string part, but the mandolin is not the score's one fretted part)
  Mandolin  1 E3  Y P3 (the string-number text names no instrument: not stated, dark yellow)
plucked-extra3.mscx: the same with the mandolin alone (the score's one fretted part): 1 E3  R P3 (stated)
plucked-import.musicxml: a mandolin and a banjo exported with <transpose><octave-change>-1: the templates' String Data
  with the file's transposition is an octave low; the window puts it back
  Mandolin  1 written B6 (sounding B5) clean (no P4 flood);  2 written F#4 (sounding F#3) Y P3
  Banjo     1 written D4 G4 B4 D5 G5 (sounding open G) clean;  2 written C4 (sounding C3) Y P3
Run: python3 tools/playability/gen_plucked_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
DIR = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability')
STEP = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
TPC = {'F': 13, 'C': 14, 'G': 15, 'D': 16, 'A': 17, 'E': 18, 'B': 19}
FULL = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
BARS = 20
DIAMOND = '<head>diamond</head>'
SLASH = '<head>slash</head>'
NOPLAY = '<play>0</play>'
ARPEGGIO = '<Arpeggio><subtype>0</subtype></Arpeggio>'
TREM = '<Tremolo><subtype>r32</subtype></Tremolo>'


def parse(name):
    step, acc, octave = name[0], name[1:-1], int(name[-1])
    alter = {'': 0, '#': 1, 'b': -1}[acc]
    return 12 * (octave + 1) + STEP[step] + alter, TPC[step] + 7 * alter


def note(name, extra=''):
    pitch, tpc = parse(name)
    return '<Note>%s<pitch>%d</pitch><tpc>%d</tpc></Note>' % (extra, pitch, tpc)


def chord(dur, names, extra='', pre=''):
    return '<Chord>%s<durationType>%s</durationType>%s</Chord>' % (pre, dur, ''.join(note(n, extra) for n in names.split()))


def w(names, extra='', pre=''):
    return chord('whole', names, extra, pre)


def h(names, extra='', pre=''):
    return chord('half', names, extra, pre)


def text(t):
    return '<StaffText><text>%s</text></StaffText>' % t


def head(c, tempo_mark):
    return ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>' % (c, c)
            + '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
            + ('<Tempo><tempo>1</tempo><followText>1</followText><text><sym>metNoteQuarterUp</sym> = 60</text></Tempo>'
               if tempo_mark else '')
            + '<Dynamic><subtype>mf</subtype></Dynamic>')


def staff(bars, c='G', tempo_mark=False):
    out = []
    for b in range(1, BARS + 1):
        out.append('<Measure><voice>%s%s</voice></Measure>' % (head(c, tempo_mark) if b == 1 else '', bars.get(b, FULL)))
    return out


def part(name, iid, program, clef, strings=None, tab=False):
    sd = ''
    if strings:
        sd = '<StringData><frets>24</frets>%s</StringData>' % ''.join('<string>%d</string>' % s for s in strings)
    idx = '<instrumentId>%s</instrumentId>' % iid if iid else ''
    if tab:
        st = ('<Staff id="1"><StaffType group="tablature"><name>tab%dStrCommon</name><lines>%d</lines></StaffType>'
              '<defaultClef>TAB</defaultClef></Staff>' % (len(strings), len(strings)))
    else:
        st = '<Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType><defaultClef>%s</defaultClef></Staff>' % clef
    return ('<Part>%s<trackName>%s</trackName><Instrument><longName>%s</longName><trackName>%s</trackName>%s%s'
            '<Channel><program value="%d"/></Channel></Instrument></Part>' % (st, name, name, name, idx, sd, program))


def write(fn, parts, staves):
    body = ''.join('<Staff id="%d">%s</Staff>\n' % (i + 1, ''.join(bars)) for i, bars in enumerate(staves))
    with open(os.path.join(DIR, fn), 'w', encoding='utf-8') as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n<programVersion>3.6.2</programVersion>\n'
                '<Score>\n<Division>480</Division>\n' + ''.join(parts) + '\n' + body + '</Score>\n</museScore>\n')
    print('wrote', fn)


FIVE = 'G3 D4 A4 E5 B5'
OPEN_G = 'D3 G3 B3 D4 G4'
SEVEN = 'E2 A2 D3 G3 B3 E4 G4'
OUT = 'C2 G3 C4 E4 A4 D5'
MANDOLIN = [55, 62, 69, 76]
mandolin = {
    1: w('G3 D4 A4 E5'), 2: w(FIVE), 3: w('G3 A3'), 4: w('G3 D4'), 5: w('F#3'), 6: w('A6'), 7: w('B6'),
    9: ''.join(chord('16th', 'C7') for _ in range(16)),
    10: w('G4', pre=TREM), 11: w('D4 B4', pre=TREM),
    12: h('A4', pre='<Tremolo><subtype>c32</subtype></Tremolo>') + h('E5'),
    13: h('A3 F#5') + h('B3 D5'), 14: h('D4 G4 B4 G5') + h('A3 C#6'),
    15: w('G#3 D#4 A#4 C6'), 16: w('G#3 A#4 B4'), 17: w('E6', DIAMOND), 18: w(FIVE, SLASH), 19: w(FIVE, NOPLAY),
    20: w(FIVE, pre=ARPEGGIO)}
banjo5 = {1: w(OPEN_G), 2: w('D3 G3 B3 D4 G4 A4'), 3: w('D3 D#3'), 4: w('C3'), 5: w('A5'), 6: w('A#5'),
          7: ''.join(chord('eighth', 'B5') for _ in range(8)), 8: text('plectrum') + w(OPEN_G),
          9: text('fingers') + w(OPEN_G)}
BANJO = [67, 50, 55, 59, 62]
write('plucked-tests.mscx',
      [part('Mandolin', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('Mandolins', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('Mandolin I', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('Mandolin II', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('Mandola', 'pluck.mandola', 25, 'C3', [48, 55, 62, 69]),
       part('Mandolin S', 'pluck.mandolin', 25, 'G', [54, 62, 69, 76]),
       part('Mandolin 8', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('5-string Banjo', 'pluck.banjo', 105, 'G8vb', BANJO),
       part('Banjo', 'pluck.banjo', 105, 'G8vb', BANJO),
       part('Banjo S', 'pluck.banjo', 105, 'G8vb', [67, 48, 55, 59, 62]),
       part('Banjo T', 'pluck.banjo', 105, 'G8vb'),
       part('Banjo T', 'pluck.banjo', 105, 'G8vb', [79, 62, 67, 71, 74], tab=True),
       part('Tenor Banjo', 'pluck.banjo.tenor', 105, 'G8vb', [48, 55, 62, 69]),
       part('Tenor Banjo 2', 'pluck.banjo.tenor', 105, 'G8vb', [43, 50, 57, 64]),
       part('Ukulele', 'pluck.ukulele', 24, 'G', [67, 60, 64, 69]),
       part('Ukulele Low', 'pluck.ukulele', 24, 'G', [55, 60, 64, 69]),
       part('Ukulele X', 'pluck.ukulele', 24, 'G', [55, 60, 64, 69]),
       part('Baritone Ukulele', 'pluck.ukulele.tenor', 24, 'G8vb', [50, 55, 59, 64]),
       part('Baritone Ukulele 2', 'pluck.ukulele.tenor', 24, 'G8vb', [67, 60, 64, 69]),
       part('Octave Mandolin', 'pluck.mandolin.octave', 25, 'G8vb', [43, 50, 57, 64]),
       part('Banjolele', '', 105, 'G'),
       part('8-string Ukulele', 'pluck.ukulele', 24, 'G', [67, 60, 64, 69]),
       part('Lute', '', 24, 'G'),
       part('Cello Banjo', 'pluck.banjo', 105, 'F', [55, 36, 43, 47, 50]),
       part('Guitar', 'pluck.guitar.nylon-string', 24, 'G8vb', [40, 45, 50, 55, 59, 64])],
      [staff(mandolin, 'G', True),
       staff({1: w(FIVE)}),
       staff({1: w(FIVE)}),
       staff({}),
       staff({1: w(OUT)}, 'C3'),
       staff({1: w('E3'), 2: w('F#3 G3')}),
       staff({1: text('scord. G G D D A A E Eb') + w('G3 D4 A4 E5'), 2: w(FIVE)}),
       staff(banjo5, 'G8vb'),
       staff({1: w('D3 G3 B3 D4 G4 A4')}, 'G8vb'),
       staff({1: w('C3 C#3')}, 'G8vb'),
       staff({1: w(OPEN_G), 2: w('C3')}, 'G8vb'),
       staff({1: w(OPEN_G), 2: w('C3')}, 'TAB'),
       staff({1: w('C3 G3 D4 A4 E5'), 2: w('C3 G3 D4 A4'), 3: w('B5'), 4: w('C6')}, 'G8vb'),
       staff({1: w('G2 G#2'), 2: w('F#5'), 3: w('G5')}, 'G8vb'),
       staff({1: w('G4 C4 E4 A4'), 2: w('C4 D4'), 3: w('C4 E4 G4 A4 C5'), 4: w('B3'), 5: w('A5'), 6: w('A#5')}),
       staff({1: w('B3'), 2: w('F#3')}),
       staff({1: text('Tuning: G C E A') + w('F#3')}),
       staff({1: w('A#5'), 2: w('B5')}, 'G8vb'),
       staff({1: w('D3')}, 'G8vb'),
       staff({1: w(OUT)}, 'G8vb'),
       staff({1: w(OUT)}),
       staff({1: w(OUT)}),
       staff({1: w(OUT)}),
       staff({1: w('G2 C3')}, 'F'),
       staff({1: w(SEVEN, SLASH), 2: w(SEVEN, NOPLAY), 3: w(SEVEN)}, 'G8vb')])

SYS = '<SystemText><text>Tuning: G C E A</text></SystemText>'
write('plucked-extra.mscx',
      [part('Mandolin', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('Ukulele', 'pluck.ukulele', 24, 'G', [67, 60, 64, 69]),
       part('Banjo', 'pluck.banjo', 105, 'G8vb', BANJO),
       part('Mandolin C', 'pluck.mandolin', 25, 'G', MANDOLIN)],
      [staff({1: SYS + w('G3 D4 A4 E5'), 2: w('F#3'), 3: w('B6'), 6: w('B6'), 7: w('B6'), 8: w('G3')}, 'G', True),
       staff({1: w('G4 C4 E4 A4')}),
       staff({1: h('D3 D#3') + h('D3 D#3'), 2: w('D3 D#3'),
              3: ''.join(chord('eighth', 'C3') for _ in range(4)) + '<Rest><durationType>half</durationType></Rest>'}, 'G8vb'),
       staff({1: w('D3'), 2: w('D3')})])

write('plucked-extra2.mscx',
      [part('Mandolin', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('5-string Banjo', 'pluck.banjo', 105, 'G8vb', BANJO)],
      [staff({1: u'<SystemText><text>\u2462=F#</text></SystemText>' + w('E3')}, 'G', True),
       staff({1: w(OPEN_G)}, 'G8vb')])

write('plucked-extra3.mscx',
      [part('Mandolin', 'pluck.mandolin', 25, 'G', MANDOLIN)],
      [staff({1: u'<SystemText><text>\u2462=F#</text></SystemText>' + w('E3')}, 'G', True)])

write('plucked-single.mscx',
      [part('Mandolin I', 'pluck.mandolin', 25, 'G', MANDOLIN),
       part('Guitar', 'pluck.guitar.nylon-string', 24, 'G8vb', [40, 45, 50, 55, 59, 64])],
      [staff({1: w(FIVE)}, 'G', True), staff({}, 'G8vb')])


# MusicXML: written pitches, <transpose><octave-change>-1 (the templates' String Data + the file's transposition is an
# octave low)
def xnote(step, alter, octave, chord=False):
    return ('<note>%s<pitch><step>%s</step>%s<octave>%d</octave></pitch><duration>4</duration><voice>1</voice>'
            '<type>whole</type></note>' % ('<chord/>' if chord else '', step, '<alter>%d</alter>' % alter if alter else '', octave))


def xpart(pid, name, sound, program, measures):
    return ('<score-part id="%s"><part-name>%s</part-name><score-instrument id="%s-I1"><instrument-name>%s</instrument-name>'
            '<instrument-sound>%s</instrument-sound></score-instrument><midi-instrument id="%s-I1"><midi-channel>%s</midi-channel>'
            '<midi-program>%d</midi-program></midi-instrument></score-part>'
            % (pid, name, pid, name, sound, pid, pid[1:], program),
            '<part id="%s"><measure number="1"><attributes><divisions>1</divisions><key><fifths>0</fifths></key><time>'
            '<beats>4</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef><transpose>'
            '<diatonic>0</diatonic><chromatic>0</chromatic><octave-change>-1</octave-change></transpose></attributes>'
            '<direction placement="below"><direction-type><dynamics><mf/></dynamics></direction-type></direction>'
            % pid + measures[0] + '</measure>'
            + ''.join('<measure number="%d">%s</measure>' % (i + 2, m) for i, m in enumerate(measures[1:])) + '</part>')


m_list, m_part = xpart('P1', 'Mandolin', 'pluck.mandolin', 26, [xnote('B', 0, 6), xnote('F', 1, 4)])
b_list, b_part = xpart('P2', 'Banjo', 'pluck.banjo', 106,
                       [xnote('D', 0, 4) + xnote('G', 0, 4, True) + xnote('B', 0, 4, True) + xnote('D', 0, 5, True)
                        + xnote('G', 0, 5, True), xnote('C', 0, 4)])
XML = ('<?xml version="1.0" encoding="UTF-8" standalone="no"?>\n'
       '<!DOCTYPE score-partwise PUBLIC "-//Recordare//DTD MusicXML 3.1 Partwise//EN" "http://www.musicxml.org/dtds/partwise.dtd">\n'
       '<score-partwise version="3.1"><part-list>' + m_list + b_list + '</part-list>' + m_part + b_part + '</score-partwise>\n')
with open(os.path.join(DIR, 'plucked-import.musicxml'), 'w', encoding='utf-8') as f:
    f.write(XML)
print('wrote plucked-import.musicxml')
