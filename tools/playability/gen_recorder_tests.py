#!/usr/bin/env python3
"""Write mtest/libmscore/playability/recorder-tests.mscx: the recorder checks REC-* for tst_playability::recorders
(research/plan-sax-recorders-v2.md section 3, owner-approved 2026-12-22; ranges REC_RANGES in playabilityrules.h).
4/4, quarter notes, SOUNDING pitches as MuseScore stores them; each part carries its template's clef and MuseScore's
ranges (aPitchRange / pPitchRange from instruments.xml). R = red row, W = dark yellow row, T = teal (notation) row.

From the templates (octave settled by the clef):
  Sopranino Recorder (G8va; books F5-G7, MuseScore 77-100 / 77-103)   1 E5 R · F5 · G7 · G#7 W (above both)
  Soprano Recorder (G8va; C5-D7, 72-93 / 72-103)   1 B4 R · C5 · D7 · D#7 W (inside MuseScore's)  2 G#7 W (above both)
                                                   3 grace B4 before C5: R on the grace  4 half B4 tied to half B4: one R row
  Alto Recorder (G; F4-G6, 65-88 / 64-96)          1 Eb4 R · E4 W (below the books, inside MuseScore's) · F4 · G6
                                                   2 G#6 W · C7 W · C#7 W (above both)
  Tenor Recorder (G; C4-D6, 60-81 / 60-91)         1 B3 R · C4 · D6 · D#6 W  2 G6 W · G#6 W (above both)
  Bass Recorder (F8va; F3-G5, 53-74 / 53-77)       1 E3 R · F3 · F#5 W · G5 W (inside the books, above MuseScore's)
                                                   2 G#5 W (above both)
  Greatbass Recorder (F8va; C3-D5, 48-69 / 48-72)  1 B2 R · C3 · C#5 W · D5 W  2 D#5 W
  Contrabass Recorder (F; F2-G4, 41-62 / 41-65)    1 E2 R · F2 · F#4 W · G4 W  2 G#4 W
The octave not settled by the clef:
  Soprano Recorder 2 (plain G: a school edition stored at written pitch)   1 C4 B4 C5 D6  2 B3: shift +12; T on C4, B4
                                                   (one row for the stretch); B3 W (outside even an octave up, never red)
  Soprano Recorder 3 (plain G, stored at sounding pitch)   1 C5 D7: shift 0 fits, no rows
  Alto Recorder 2 (G8va by mistake)                1 F5 C6 G7: shift -12; T on G7 (outside MuseScore's amateur range)
  Bass Recorder 2 (plain G at sounding pitch, Sevsay p. 137)   1 F3 G5: shift 0 fits, no rows
  Soprano Recorder 4 (G8va, an 8va line)           1 Bb4 under the line (sounds Bb5): no rows (the range is on ppitch)
Size by name, generic id (MuseScore's generic ranges 72-93 / 72-98, not the size's: the books alone, never red):
  Recorder (no size)                               1 F4 B4 C5 G6  2 E2: T on F4, B4 (one row); E2 outside F2-G7: no row
  Altblockflöte (alto)                             1 Eb4 W
  Treble Recorder (alto)                           1 Eb4 W · F4 G4 B4  2 C5 F4: T on F4 G4 B4 F4 (inside the books, outside
                                                   the generic amateur range), one row for the stretch
  Descant Recorder (soprano, G8va)                 1 B4 W
  Alto (no instrument id, no family word)          1 Eb4: no recorder row
  Flauto (wind.flutes.flute)                       1 C4 D7: no recorder row
  Descant Recorder 2 (the alto's id and ranges, G) 1 Eb4 R, the row saying the name says soprano
  Recorders (soprano id, G8va)                     1 B4 R  2 a change to the alto recorder and a G clef, Eb4 R (alto)
  Alto Recorder 3 (alto id, G)                     1 Eb4 R  2 a change to the soprano recorder and a G8va clef, B4 R
                                                   (soprano): no "name says" (the instrument in force's own name decides)
  Bass Recorder 3 (generic id, plain F: unsettled) 1 F3 C4 G4 G5: shift 0; T on F3 C4 G4 (one row, as a settled stretch)
  Tenor Recorder 2 (generic id, G8va: unsettled)   1 C4 F4 B4 D6: shift 0; T on C4 F4 B4 (one row)
Run: python3 tools/playability/gen_recorder_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability', 'recorder-tests.mscx')
TPC = {'C': 14, 'D': 16, 'E': 18, 'F': 13, 'G': 15, 'A': 17, 'B': 19}
PC = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
BARS = 4
REST = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
QREST = '<Rest><durationType>quarter</durationType></Rest>'
OTTAVA_ON = '<Spanner type="Ottava"><Ottava><subtype>8va</subtype></Ottava><next><location><measures>1</measures></location></next></Spanner>'
OTTAVA_OFF = '<Spanner type="Ottava"><prev><location><measures>-1</measures></location></prev></Spanner>'
TIE_START = '<Spanner type="Tie"><Tie></Tie><next><location><fractions>1/2</fractions></location></next></Spanner>'
TIE_END = '<Spanner type="Tie"><prev><location><fractions>-1/2</fractions></location></prev></Spanner>'


def parse(name):
    letter, rest = name[0], name[1:]
    acc = 0
    while rest and rest[0] in '#b':
        acc += 1 if rest[0] == '#' else -1
        rest = rest[1:]
    return (int(rest) + 1) * 12 + PC[letter] + acc, TPC[letter] + 7 * acc


def note(name, tie=''):
    pitch, tpc = parse(name)
    return '<Note>%s<pitch>%d</pitch><tpc>%d</tpc></Note>' % (tie, pitch, tpc)


def quarters(names):
    return ''.join('<Chord><durationType>quarter</durationType>%s</Chord>' % note(n) for n in names) + QREST * (4 - len(names))


GRACE_BAR = ('<Chord><durationType>eighth</durationType><acciaccatura/>%s</Chord>' % note('B4')
             + '<Chord><durationType>quarter</durationType>%s</Chord>' % note('C5') + QREST * 3)
TIED_BAR = ('<Chord><durationType>half</durationType>%s</Chord>' % note('B4', TIE_START)
            + '<Chord><durationType>half</durationType>%s</Chord>' % note('B4', TIE_END))


def head(clef):
    return ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>'
            '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
            '<Dynamic><subtype>mf</subtype></Dynamic>' % (clef, clef))


def part(name, iid, clef, ranges, program=74):
    a, p = ranges
    idtag = '<instrumentId>%s</instrumentId>' % iid if iid else ''
    return ('<Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType>'
            '<defaultClef>%s</defaultClef></Staff><trackName>%s</trackName><Instrument><longName>%s</longName>'
            '<trackName>%s</trackName><minPitchP>%d</minPitchP><maxPitchP>%d</maxPitchP><minPitchA>%d</minPitchA>'
            '<maxPitchA>%d</maxPitchA>%s<clef>%s</clef><Channel><program value="%d"/></Channel></Instrument></Part>'
            % (clef, name, name, name, p[0], p[1], a[0], a[1], idtag, clef, program))


R = 'wind.flutes.recorder'
GENERIC = ((72, 93), (72, 98))
parts, staves = [], []


def add(name, iid, clef, ranges, bars, program=74):
    parts.append(part(name, iid, clef, ranges, program))
    out = bars + [REST] * (BARS - len(bars))
    out[0] = head(clef) + out[0]
    staves.append(out)


add('Sopranino Recorder', R + '.sopranino', 'G8va', ((77, 100), (77, 103)), [quarters(['E5', 'F5', 'G7', 'G#7'])])
add('Soprano Recorder', R + '.soprano', 'G8va', ((72, 93), (72, 103)),
    [quarters(['B4', 'C5', 'D7', 'D#7']), quarters(['G#7']), GRACE_BAR, TIED_BAR])
add('Alto Recorder', R + '.alto', 'G', ((65, 88), (64, 96)), [quarters(['Eb4', 'E4', 'F4', 'G6']), quarters(['G#6', 'C7', 'C#7'])])
add('Tenor Recorder', R + '.tenor', 'G', ((60, 81), (60, 91)), [quarters(['B3', 'C4', 'D6', 'D#6']), quarters(['G6', 'G#6'])])
add('Bass Recorder', R + '.bass', 'F8va', ((53, 74), (53, 77)), [quarters(['E3', 'F3', 'F#5', 'G5']), quarters(['G#5'])])
add('Greatbass Recorder', R + '.great-bass', 'F8va', ((48, 69), (48, 72)), [quarters(['B2', 'C3', 'C#5', 'D5']), quarters(['D#5'])])
add('Contrabass Recorder', R + '.contrabass', 'F', ((41, 62), (41, 65)), [quarters(['E2', 'F2', 'F#4', 'G4']), quarters(['G#4'])])
add('Soprano Recorder 2', R + '.soprano', 'G', ((72, 93), (72, 103)), [quarters(['C4', 'B4', 'C5', 'D6']), quarters(['B3'])])
add('Soprano Recorder 3', R + '.soprano', 'G', ((72, 93), (72, 103)), [quarters(['C5', 'D7'])])
add('Alto Recorder 2', R + '.alto', 'G8va', ((65, 88), (64, 96)), [quarters(['F5', 'C6', 'G7'])])
add('Bass Recorder 2', R + '.bass', 'G', ((53, 74), (53, 77)), [quarters(['F3', 'G5'])])
add('Soprano Recorder 4', R + '.soprano', 'G8va', ((72, 93), (72, 103)), [OTTAVA_ON + quarters(['Bb4']), OTTAVA_OFF + REST])
add('Recorder', R, 'G8va', GENERIC, [quarters(['F4', 'B4', 'C5', 'G6']), quarters(['E2'])])
add('Altblockflöte', R, 'G', GENERIC, [quarters(['Eb4'])])
add('Treble Recorder', R, 'G', GENERIC, [quarters(['Eb4', 'F4', 'G4', 'B4']), quarters(['C5', 'F4'])])
add('Descant Recorder', R, 'G8va', GENERIC, [quarters(['B4'])])
add('Alto', '', 'G', GENERIC, [quarters(['Eb4'])])
add('Flauto', 'wind.flutes.flute', 'G', ((60, 93), (59, 98)), [quarters(['C4', 'D7'])], 73)
add('Descant Recorder 2', R + '.alto', 'G', ((65, 88), (64, 96)), [quarters(['Eb4'])])
ALTO_CHANGE = ('<Clef><concertClefType>G</concertClefType><transposingClefType>G</transposingClefType></Clef>'
               '<InstrumentChange><Instrument id="alto-recorder"><longName>Alto Recorder</longName><trackName>Alto Recorder</trackName>'
               '<minPitchP>64</minPitchP><maxPitchP>96</maxPitchP><minPitchA>65</minPitchA><maxPitchA>88</maxPitchA>'
               '<instrumentId>wind.flutes.recorder.alto</instrumentId><clef>G</clef><Channel><program value="74"/></Channel>'
               '</Instrument><text>To Alto Recorder</text></InstrumentChange>')
add('Recorders', R + '.soprano', 'G8va', ((72, 93), (72, 103)), [quarters(['B4']), ALTO_CHANGE + quarters(['Eb4'])])
SOPRANO_CHANGE = ('<Clef><concertClefType>G8va</concertClefType><transposingClefType>G8va</transposingClefType></Clef>'
                  '<InstrumentChange><Instrument id="soprano-recorder"><longName>Soprano Recorder</longName>'
                  '<trackName>Soprano Recorder</trackName><minPitchP>72</minPitchP><maxPitchP>103</maxPitchP>'
                  '<minPitchA>72</minPitchA><maxPitchA>93</maxPitchA><instrumentId>wind.flutes.recorder.soprano</instrumentId>'
                  '<clef>G8va</clef><Channel><program value="74"/></Channel></Instrument><text>To Soprano Recorder</text>'
                  '</InstrumentChange>')
add('Alto Recorder 3', R + '.alto', 'G', ((65, 88), (64, 96)), [quarters(['Eb4']), SOPRANO_CHANGE + quarters(['B4'])])
add('Bass Recorder 3', R, 'F', GENERIC, [quarters(['F3', 'C4', 'G4', 'G5'])])
add('Tenor Recorder 2', R, 'G8va', GENERIC, [quarters(['C4', 'F4', 'B4', 'D6'])])

body = ''.join('<Staff id="%d">%s</Staff>\n' % (i + 1, ''.join('<Measure><voice>%s</voice></Measure>' % b for b in bars))
               for i, bars in enumerate(staves))
with open(OUT, 'w', encoding='utf-8') as f:
    f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n'
            '<programVersion>3.6.2</programVersion>\n<Score>\n<Division>480</Division>\n'
            + ''.join(parts) + '\n' + body + '</Score>\n</museScore>\n')
print('wrote', os.path.relpath(OUT))
