#!/usr/bin/env python3
"""Write mtest/libmscore/playability/saxalt-tests.mscx: the saxophone altissimo rows SX1-SX7 and fix F2 (the written pitch
from the part's own transposition) for tst_playability::saxAltissimo (research/plan-sax-recorders-v2.md section 2,
owner-approved 2026-12-22; rules in w2b1_rules.py). 4/4, quarter notes unless stated, every staff mf unless stated.
Parts are given WRITTEN, stored at concert pitch. Every SX row is dark yellow.

Alto Saxophone (wind.reed.saxophone.alto, -9)
  1  F6 F#6 G6 C7          F6 nothing; F#6 SX1; G6, C7 SX2
  2  C#7 E7 G7 F#7         SX3 each (F#7 sounds A6, above MuseScore's professional top: dark yellow, not red)
  3  8va line, written G5  SX2 (ppitch takes the ottava: written G6)
  5  half C#7 tied to half C#7   one SX3 row
  6  grace C#7 before A6   SX3 on the grace, SX2 on A6
  7-8  G6 x 8              one SX2 row (a run of one note), eight marks
  9  A6 G6                 SX2 twice (a new note each)
  10 pp C#7                SX3 only (no soft-top row: D21)
Tenor Saxophone (-14)       1 F#6 G6 C7 C#7: SX1, SX2, SX2, SX3
Alto Sax (wind.reed.saxophone, the generic id, part transposition -9: F2)   1 F#6 G6: SX1, SX2 at the alto's written
                            pitches  2 pp Bb3: W2-SAX-LOW-B (dark yellow since F1)
Sax (wind.reed.saxophone, no transposition: an import without <transpose>)   1 the notes the generic id's -14 would read
                            as written F#6 G6 C#7  2 pp sounding Ab2 (written Bb3 at -14): no SX, no W2-SAX row
Baritone Saxophone (-21)    1 F#6 G6 C7 C#7: SX1, SX4-BAR, SX4-BAR, SX3
Soprano Saxophone (-2)      1 F#6 G6 B6 C7: SX1, SX4-SOP x 3  2 C#7: SX3
Sopranino Saxophone (+3)    1 Eb6 E6 G6 C#7: Eb6 nothing; SX5 on E6, G6, C#7 (no SX1-SX4)
Bass Saxophone (-26)        1 Eb6 E6 C7: Eb6 nothing; SX6 on E6, C7
Contrabass Saxophone (-33)  1 F6 F#6: SX7 on F#6  2 pp Bb3: nothing (no W2-SAX-LOW for the new wind data entry)
Melody Saxophone (-12)      1 G6: nothing (no book covers it; no wind data)
Critic fixes and the plan's remaining cases (2026-12-23):
Tenor Saxophone             2 G6, rest, G6: two SX2 rows (a rest ends the run)
Bari (wind.reed.saxophone, -21: the generic id sized by its transposition)   1 F#6 G6: SX1, SX4-BAR
Alto Saxophone 3 (alto id, part transposition -21: an octave slip, read with the alto's -9)   1 F#6: SX1
Alto Saxophones 1-2 (plural)   1 F#6: SX1
Alto Saxophone 4            1 written B6 with a trill: W5-SAX-HIGH and SX2  2 a change to flute, then G6 (flute): no SX
Trumpet in Bb 2 (part transposition -14, not the wind data's -2)   1 "written" C6 pp: no written-pitch rule, no row
English Horn 2 (part transposition -19, not the wind data's -7)     1 "written" A#3 trilled: no W5 row
Run: python3 tools/playability/gen_saxalt_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability', 'saxalt-tests.mscx')
TPC = {'C': 14, 'D': 16, 'E': 18, 'F': 13, 'G': 15, 'A': 17, 'B': 19}
PC = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
BARS = 10
REST = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
QREST = '<Rest><durationType>quarter</durationType></Rest>'
OTTAVA_ON = '<Spanner type="Ottava"><Ottava><subtype>8va</subtype></Ottava><next><location><measures>1</measures></location></next></Spanner>'
OTTAVA_OFF = '<Spanner type="Ottava"><prev><location><measures>-1</measures></location></prev></Spanner>'
TIE_START = '<Spanner type="Tie"><Tie></Tie><next><location><fractions>1/2</fractions></location></next></Spanner>'
TIE_END = '<Spanner type="Tie"><prev><location><fractions>-1/2</fractions></location></prev></Spanner>'

# written -> sounding: tpc shift (fifths), semitones down; part (diatonic, chromatic)
KEYS = {
    'alto': (3, 9, -5, -9), 'tenor': (2, 14, -8, -14), 'bari': (3, 21, -12, -21), 'soprano': (2, 2, -1, -2),
    'sopranino': (3, -3, 2, 3), 'bass': (2, 26, -15, -26), 'contrabass': (3, 33, -19, -33), 'melody': (0, 12, -7, -12),
    'none': (0, 0, 0, 0), 'alto-oct': (3, 9, -12, -21), 'tpt-oct': (2, 14, -8, -14), 'eh-oct': (1, 19, -11, -19),
}


def parse(name):
    letter, rest = name[0], name[1:]
    acc = 0
    while rest and rest[0] in '#b':
        acc += 1 if rest[0] == '#' else -1
        rest = rest[1:]
    return (int(rest) + 1) * 12 + PC[letter] + acc, TPC[letter] + 7 * acc


def note(name, key, tie=''):
    shift, semis = KEYS[key][:2]
    pitch, tpc = parse(name)
    t2 = '<tpc2>%d</tpc2>' % tpc if semis else ''
    return '<Note>%s<pitch>%d</pitch><tpc>%d</tpc>%s</Note>' % (tie, pitch - semis, tpc - shift, t2)


def chord(name, key, dur='quarter', pre='', tie=''):
    return '<Chord><durationType>%s</durationType>%s%s</Chord>' % (dur, pre, note(name, key, tie))


def quarters(names, key, dyn=''):
    out = ('<Dynamic><subtype>%s</subtype></Dynamic>' % dyn) if dyn else ''
    out += ''.join(chord(n, key) for n in names)
    return out + QREST * (4 - len(names))


def head():
    return ('<Clef><concertClefType>G</concertClefType><transposingClefType>G</transposingClefType></Clef>'
            '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
            '<Dynamic><subtype>mf</subtype></Dynamic>')


def part(name, iid, key, program):
    dia, chrom = KEYS[key][2:]
    tr = ('<transposeDiatonic>%d</transposeDiatonic><transposeChromatic>%d</transposeChromatic>' % (dia, chrom)
          if chrom else '')
    return ('<Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType>'
            '<defaultClef>G</defaultClef></Staff><trackName>%s</trackName><Instrument><longName>%s</longName>'
            '<trackName>%s</trackName><instrumentId>%s</instrumentId>%s<Channel><program value="%d"/></Channel>'
            '</Instrument></Part>' % (name, name, name, iid, tr, program))


parts, staves = [], []


def add(name, iid, key, program, bars):
    parts.append(part(name, iid, key, program))
    out = bars + [REST] * (BARS - len(bars))
    out[0] = head() + out[0]
    staves.append(out)


alto = [quarters(['F6', 'F#6', 'G6', 'C7'], 'alto'),
        quarters(['C#7', 'E7', 'G7', 'F#7'], 'alto'),
        OTTAVA_ON + chord('G5', 'alto') + QREST * 3,
        OTTAVA_OFF + REST,
        chord('C#7', 'alto', 'half', tie=TIE_START) + chord('C#7', 'alto', 'half', tie=TIE_END),
        '<Chord><durationType>eighth</durationType><acciaccatura/>%s</Chord>' % note('C#7', 'alto')
        + chord('A6', 'alto') + QREST * 3,
        quarters(['G6'] * 4, 'alto'),
        quarters(['G6'] * 4, 'alto'),
        quarters(['A6', 'G6'], 'alto'),
        quarters(['C#7'], 'alto', 'pp')]
add('Alto Saxophone', 'wind.reed.saxophone.alto', 'alto', 65, alto)
add('Tenor Saxophone', 'wind.reed.saxophone.tenor', 'tenor', 66, [quarters(['F#6', 'G6', 'C7', 'C#7'], 'tenor'),
                                                                   chord('G6', 'tenor') + QREST + chord('G6', 'tenor') + QREST])
add('Alto Sax', 'wind.reed.saxophone', 'alto', 65, [quarters(['F#6', 'G6'], 'alto'), quarters(['Bb3'], 'alto', 'pp')])
# stored at the pitches a -14 saxophone would read as written F#6 G6 C#7 and Bb3, but the part has no transposition
SAX_NONE = [quarters(['E5', 'F5', 'B5'], 'none'), quarters(['Ab2'], 'none', 'pp')]
add('Sax', 'wind.reed.saxophone', 'none', 65, SAX_NONE)
add('Baritone Saxophone', 'wind.reed.saxophone.baritone', 'bari', 67, [quarters(['F#6', 'G6', 'C7', 'C#7'], 'bari')])
add('Soprano Saxophone', 'wind.reed.saxophone.soprano', 'soprano', 64,
    [quarters(['F#6', 'G6', 'B6', 'C7'], 'soprano'), quarters(['C#7'], 'soprano')])
add('Sopranino Saxophone', 'wind.reed.saxophone.sopranino', 'sopranino', 64,
    [quarters(['Eb6', 'E6', 'G6', 'C#7'], 'sopranino')])
add('Bass Saxophone', 'wind.reed.saxophone.bass', 'bass', 67, [quarters(['Eb6', 'E6', 'C7'], 'bass')])
add('Contrabass Saxophone', 'wind.reed.saxophone.contrabass', 'contrabass', 67,
    [quarters(['F6', 'F#6'], 'contrabass'), quarters(['Bb3'], 'contrabass', 'pp')])
add('Melody Saxophone', 'wind.reed.saxophone.melody', 'melody', 65, [quarters(['G6'], 'melody')])
add('Bari', 'wind.reed.saxophone', 'bari', 67, [quarters(['F#6', 'G6'], 'bari')])
add('Alto Saxophone 3', 'wind.reed.saxophone.alto', 'alto-oct', 65, [quarters(['F#6'], 'alto-oct')])
add('Alto Saxophones 1-2', 'wind.reed.saxophone.alto', 'alto', 65, [quarters(['F#6'], 'alto')])
FLUTE_CHANGE = ('<InstrumentChange><Instrument id="flute"><longName>Flute</longName><trackName>Flute</trackName>'
                '<instrumentId>wind.flutes.flute</instrumentId><Channel><program value="73"/></Channel></Instrument>'
                '<text>To Flute</text></InstrumentChange>')
add('Alto Saxophone 4', 'wind.reed.saxophone.alto', 'alto', 65,
    [chord('B6', 'alto', pre='<Articulation><subtype>ornamentTrill</subtype></Articulation>') + QREST * 3,
     FLUTE_CHANGE + chord('G6', 'none') + QREST * 3])
# other winds whose part transposition differs from the wind data's: what the player reads is unknown, so no
# written-pitch rule (not B1-TPT-HIGH on "written C6", not W5-OB-LOW on a trilled "written A#3")
add('Trumpet in Bb 2', 'brass.trumpet', 'tpt-oct', 56, [quarters(['C6'], 'tpt-oct', 'pp')])
add('English Horn 2', 'wind.reed.english-horn', 'eh-oct', 69,
    [chord('A#3', 'eh-oct', pre='<Articulation><subtype>ornamentTrill</subtype></Articulation>') + QREST * 3])

body = ''.join('<Staff id="%d">%s</Staff>\n' % (i + 1, ''.join('<Measure><voice>%s</voice></Measure>' % b for b in bars))
               for i, bars in enumerate(staves))
with open(OUT, 'w') as f:
    f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n'
            '<programVersion>3.6.2</programVersion>\n<Score>\n<Division>480</Division>\n'
            + ''.join(parts) + '\n' + body + '</Score>\n</museScore>\n')
print('wrote', os.path.relpath(OUT))
