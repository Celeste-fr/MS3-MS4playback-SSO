#!/usr/bin/env python3
"""Write the fixtures for the whole-checker audit of 2026-12-24 (tst_playability: instrumentChanges, linkedParts,
tuningAfterChange, concertPitchClefs, capo, entranceUnknownTransposition, redRulesAfterChange). 4/4, quarter = 60, every part starts with mf.
Pitches are SOUNDING as MuseScore stores them (under a capo: without the capo, which Note::ppitch adds).
R = red row, Y = dark yellow row, T = teal row.

audit-change.mscx: each part changes instrument at bar 2 ("A > B"); the part keeps its first name in the rows.
 The first instrument's checks end at the change:
  Timpani > Marimba          1 D3   2 C5, C5-A4 glissando   3 C4 E4 G4 C5 E5 (Y mallet chord: five notes)
  Trombone > Bass Trombone   1 F3   2 D2 (the bass trombone has the F attachment)
  Harp > Celesta             1 F4   2 F4 F#4 in one hand   3 C4 D4 E4 F4 G4 in one hand
  Accordion > Piano          1 C4   2 C2 on the upper staff
  Tubular Bells > Vibraphone 1 C5   2 C4 E4 G4
  Sopranos > Flute           1 C5   2 C7
  Guitar > Violin            1 E3   2 two artificial harmonics (touch 4) in sixteenths
  Tuba > Flute               1 C3   2 trill C#5
  Trumpet > Horn             1 C5   2 trill F4 (the trumpet's chart: two valves; the horn's: see the test)
  Horn > Piano               1 C4   2 C3 with "+"; Bb4 in a bass clef
  Piano > Marimba (2 staves) 1 C4   2 C2 C4 C6 (Y mallet span, no K1 red)
  Trumpet O > Pipe Organ     1 C5   2 B1 (Y below the organ's lowest key; no trumpet red)
 The second instrument's checks begin at the change:
  Glockenspiel > Timpani     1 C6   2 C5 Y (above the piccolo timpano)
  Flute > Trumpet            1 C5   2 F3 R (no fingering: between the pedal tones and F#3)
  Violin > Harp              1 A4   2 F4 F#4 T (one pedal; a respelling gives each a string)
  Guitar U > Ukulele         1 E3   2 C4 E4 G4 A4 C5 R (four strings)
  Flute G > Guitar           1 C5   2 D2 Y (below the lowest string)
  Violin B > Tubular Bells   1 A4   2 C4 E4 G4 Y (more than two chimes)
  Flute S > Sopranos         1 C5   2 C7 Y (chorus range)
  Organ > Trumpet            1 C4   2 F3 R (no fingering: between the pedal tones and F#3)
  Timpani R > Marimba > Timpani  1 D3   2 C5   3 C5 Y

audit-parts.mscx (item 3; a score whose excerpts must give the full score's rows)
  Flute; Violin I (strings.violin: a section in an orchestra) 1 G3 A3 Y; Organ (2 staves) and Pedal (a tuba's id)
  1 B0 Y organLow; Mandolin I, Mandolin II (a mandolin orchestra) 1 G3 D4 A4 E5 B5 Y; Classical Guitar (no String Data)
  1 C2 R (stated by the TAB partner) and its TAB part with the same name (D2 A2 D3 G3 B3 E4)

audit-tunings.mscx (item 5): a text of bar 1 and an instrument change at bar 2
  Violin > Viola       "scord. A3 E4 A4 E5"   1 A3 E4   2 C3 G3 (the viola's open strings)
  Violin T > Viola     as above, and "scord. B2 G3 D4 A4" at bar 2: 2 B2 G3 (the viola's own text holds)
  Mandolin > Tenor Banjo  "Tuning: G D A E"   1 G3 D4   2 C3 C#3 Y (the banjo's tuning is not stated)
  Guitar > Steel Guitar   "6=D"               1 D2      2 D2 Y (guitarLow: the new guitar's low string is E2)
  Guitar C > the same guitar again  "6=D"     1 D2      2 D2 clean (the instrument has not changed)

audit-clefs.mscx (item 6)
  Baritone Saxophone (concert bass clef, written treble)   1 C3   2 C3 tied over a change of the concert clef only
  Alto Saxophone (concert treble clef, written bass)       1 C4 T: the written clef is wrong
  Flute in a bass clef                                     1 C4 T

audit-capo.mscx (item 7): Staff Text Properties > Capo at fret 1 (guitar), 2 (mandolin), 5 (Guitar 5)
  Guitar    1 E5 diamond (fret 12 of string I)   2 E2 B2 E3 G#3 B3 E4 (the E shape)   3 Eb2 Y guitarLow
            4 B5 (sounds C6, fret 20)   5 C6 (sounds C#6) Y guitarHigh
  Guitar 5  1 E2 F2 Y (both on string VI: nothing is left below the capo; no tuning stated)
  Mandolin  1 G3 D4 A4 E5   2 F#3 Y pluckedLow   3 G#6 (sounds A#6) Y pluckedHigh   4 G6 (sounds A6)

audit-entrance.mscx (item 8)
  Trumpet (brass.trumpet, no transposition: a MusicXML import)   1 G5 clean (what the player reads is unknown)
                                                                 2 C4 slurred to Db5 Y (a leap needs no written pitch)
  Trumpet in Bb (the same id, -2)                                1 G5 Y (written A5)

audit-redrules.mscx: the red-rules cases as parts and after a change (the list is in the code below)
Run: python3 tools/playability/gen_audit_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
DIR = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability')
STEP = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
TPC = {'F': 13, 'C': 14, 'G': 15, 'D': 16, 'A': 17, 'E': 18, 'B': 19}
FULL = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
DIAMOND = '<head>diamond</head>'
TEMPO = '<Tempo><tempo>1</tempo><followText>1</followText><text><sym>metNoteQuarterUp</sym> = 60</text></Tempo>'
HALF_REST = '<Rest><durationType>half</durationType></Rest>'
TIE = '<Spanner type="Tie"><Tie></Tie><next><location><fractions>%s</fractions></location></next></Spanner>'
TIE_END = '<Spanner type="Tie"><prev><location><fractions>-%s</fractions></location></prev></Spanner>'
SLUR = '<Spanner type="Slur"><Slur></Slur><next><location><fractions>1/2</fractions></location></next></Spanner>'
SLUR_END = '<Spanner type="Slur"><prev><location><fractions>-1/2</fractions></location></prev></Spanner>'
TRILL = '<Articulation><subtype>ornamentTrill</subtype></Articulation>'
STOPPED = '<Articulation><subtype>brassMuteClosed</subtype></Articulation>'
GLISS = '<Spanner type="Glissando"><Glissando><subtype>0</subtype></Glissando><next><location><fractions>1/2</fractions></location></next></Spanner>'
GLISS_END = '<Spanner type="Glissando"><prev><location><fractions>-1/2</fractions></location></prev></Spanner>'

GUITAR = [40, 45, 50, 55, 59, 64]
INSTR = {  # name: (id, clef, program, transposition (diatonic, chromatic), strings low to high)
    'Timpani': ('drum.timpani', 'F', 47), 'Marimba': ('pitched-percussion.marimba', 'G', 12),
    'Trombone': ('brass.trombone.tenor', 'F', 57), 'Bass Trombone': ('brass.trombone.bass', 'F', 57),
    'Harp': ('pluck.harp', 'G', 46), 'Celesta': ('keyboard.celesta', 'G', 8),
    'Accordion': ('keyboard.accordion', 'G', 21), 'Piano': ('keyboard.piano', 'G', 0),
    'Tubular Bells': ('pitched-percussion.tubular-bells', 'G', 14), 'Vibraphone': ('pitched-percussion.vibraphone', 'G', 11),
    'Glockenspiel': ('pitched-percussion.glockenspiel', 'G', 9),
    'Sopranos': ('voice.soprano', 'G', 52), 'Flute': ('wind.flutes.flute', 'G', 73),
    'Guitar': ('pluck.guitar.nylon-string', 'G8vb', 24, None, GUITAR),
    'Violin': ('strings.violin', 'G', 40, None, [55, 62, 69, 76]), 'Viola': ('strings.viola', 'C3', 41, None, [48, 55, 62, 69]),
    'Tuba': ('brass.tuba', 'F', 58), 'Trumpet': ('brass.trumpet.c', 'G', 56), 'Horn': ('brass.french-horn', 'G', 60, (-4, -7)),
    'Pipe Organ': ('keyboard.organ.pipe', 'G', 19), 'Organ': ('keyboard.organ.pipe', 'G', 19),
    'Ukulele': ('pluck.ukulele', 'G', 24, None, [67, 60, 64, 69]),
    'Mandolin': ('pluck.mandolin', 'G', 25, None, [55, 62, 69, 76]),
    'Tenor Banjo': ('pluck.banjo.tenor', 'G', 105, None, [48, 55, 62, 69]),
    'Steel Guitar': ('pluck.guitar.nylon-string', 'G8vb', 25, None, GUITAR),
}


def parse(name):
    step, acc, octave = name[0], name[1:-1], int(name[-1])
    alter = {'': 0, '#': 1, 'b': -1}[acc]
    return 12 * (octave + 1) + STEP[step] + alter, TPC[step] + 7 * alter


def note(name, extra=''):
    pitch, tpc = parse(name)
    return '<Note>%s<pitch>%d</pitch><tpc>%d</tpc></Note>' % (extra, pitch, tpc)


def chord(dur, names, extra='', pre=''):
    return '<Chord>%s<durationType>%s</durationType>%s</Chord>' % (pre, dur, ''.join(note(n, extra) for n in names.split()))


def raw(dur, notes, pre=''):
    return '<Chord>%s<durationType>%s</durationType>%s</Chord>' % (pre, dur, notes)


def whole(names, extra='', pre=''):
    return chord('whole', names, extra, pre)


def clef(concert, written=None):
    return '<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>' % (concert, written or concert)


def text(t):
    return '<StaffText><text>%s</text></StaffText>' % t


def capo(fret):
    return '<StaffText><capo fretId="%d"/><text>Capo %d</text></StaffText>' % (fret + 1, fret)


def instrument(name, spec, tag=''):
    iid, _, program = spec[:3]
    tr = spec[3] if len(spec) > 3 else None
    strings = spec[4] if len(spec) > 4 else None
    data = ''
    if strings:
        data = '<StringData><frets>24</frets>%s</StringData>' % ''.join('<string>%d</string>' % s for s in strings)
    t = '<transposeDiatonic>%d</transposeDiatonic><transposeChromatic>%d</transposeChromatic>' % tr if tr else ''
    return ('<Instrument%s><longName>%s</longName><trackName>%s</trackName>%s<instrumentId>%s</instrumentId>%s'
            '<Channel><program value="%d"/></Channel></Instrument>' % (tag, name, name, t, iid, data, program))


def change(name, long_name=None):
    return '<InstrumentChange>%s<text>To %s</text></InstrumentChange>' % (instrument(long_name or name, INSTR[name]), name)


class File:
    def __init__(self, bars):
        self.bars, self.parts, self.staves = bars, [], []

    def part(self, name, spec, staves, tab=False, clefs=None):
        """staves: one list of bars per staff; a bar is None (a rest) or its XML"""
        spec = INSTR[spec] if isinstance(spec, str) else spec
        defs, base = '', len(self.staves)
        for bars in staves:
            sid = len(self.staves) + 1
            c = clefs[len(self.staves) - base] if clefs else (spec[1], spec[1])
            if defs and not clefs:
                c = ('F', 'F')
            kind = ('<StaffType group="tablature"><name>tab6StrCommon</name><lines>6</lines></StaffType>' if tab
                    else '<StaffType group="pitched"><name>stdNormal</name></StaffType>')
            defs += '<Staff id="%d">%s<defaultClef>%s</defaultClef></Staff>' % (sid, kind, c[1])
            first = ('' if tab else clef(*c)) + '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>'
            first += (TEMPO if sid == 1 else '') + '<Dynamic><subtype>mf</subtype></Dynamic>'
            bars = [b or FULL for b in bars] + [FULL] * (self.bars - len(bars))
            self.staves.append((sid, [first + bars[0]] + bars[1:]))
        self.parts.append('<Part>%s<trackName>%s</trackName>%s</Part>' % (defs, name, instrument(name, spec)))

    def write(self, name):
        body = ''.join('<Staff id="%d">%s</Staff>\n' % (sid, ''.join('<Measure><voice>%s</voice></Measure>' % b for b in bars))
                       for sid, bars in self.staves)
        with open(os.path.join(DIR, name), 'w', encoding='utf-8') as f:
            f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n<programVersion>3.6.2</programVersion>\n'
                    '<Score>\n<Division>480</Division>\n' + ''.join(self.parts) + '\n' + body + '</Score>\n</museScore>\n')
        print('wrote', name)


REST2 = [None, None]

f = File(3)
f.part('Timpani', 'Timpani', [[whole('D3'), change('Marimba') + raw('half', note('C5', GLISS)) + raw('half', note('A4', GLISS_END)),
                               whole('C4 E4 G4 C5 E5')]])
f.part('Trombone', 'Trombone', [[whole('F3'), change('Bass Trombone') + whole('D2')]])
f.part('Harp', 'Harp', [[whole('F4'), change('Celesta') + whole('F4 F#4'), whole('C4 D4 E4 F4 G4')], REST2])
f.part('Accordion', 'Accordion', [[whole('C4'), change('Piano') + whole('C2')], REST2])
f.part('Tubular Bells', 'Tubular Bells', [[whole('C5'), change('Vibraphone') + whole('C4 E4 G4')]])
f.part('Sopranos', 'Sopranos', [[whole('C5'), change('Flute') + whole('C7')]])
HARM = raw('16th', note('A4') + note('D5', DIAMOND)) + raw('16th', note('B4') + note('E5', DIAMOND))
f.part('Guitar', 'Guitar', [[whole('E3'), change('Violin') + HARM + '<Rest><durationType>eighth</durationType></Rest>'
                             + '<Rest><durationType>quarter</durationType></Rest>' + HALF_REST]])
f.part('Tuba', 'Tuba', [[whole('C3'), change('Flute') + whole('C#5', pre=TRILL)]])
f.part('Trumpet', 'Trumpet', [[whole('C5'), change('Horn') + whole('F4', pre=TRILL)]])
f.part('Horn', 'Horn', [[whole('C4'), change('Piano') + whole('C3', pre=STOPPED), clef('F') + whole('Bb4')]])
f.part('Piano', 'Piano', [[whole('C4'), change('Marimba') + whole('C2 C4 C6')], REST2])
f.part('Trumpet O', 'Trumpet', [[whole('C5'), change('Pipe Organ') + whole('B1')]])
f.part('Glockenspiel', 'Glockenspiel', [[whole('C6'), change('Timpani') + whole('C5')]])
f.part('Flute', 'Flute', [[whole('C5'), change('Trumpet') + whole('F3')]])
f.part('Violin', 'Violin', [[whole('A4'), change('Harp') + whole('F4 F#4')]])
f.part('Guitar U', 'Guitar', [[whole('E3'), change('Ukulele') + whole('C4 E4 G4 A4 C5')]])
f.part('Flute G', 'Flute', [[whole('C5'), change('Guitar') + whole('D2')]])
f.part('Violin B', 'Violin', [[whole('A4'), change('Tubular Bells') + whole('C4 E4 G4')]])
f.part('Flute S', 'Flute', [[whole('C5'), change('Sopranos') + whole('C7')]])
f.part('Organ', 'Organ', [[whole('C4'), change('Trumpet') + whole('F3')]])
f.part('Timpani R', 'Timpani', [[whole('D3'), change('Marimba') + whole('C5'), change('Timpani') + whole('C5')]])
f.write('audit-change.mscx')

f = File(2)
f.part('Flute', 'Flute', [[whole('C5')]])
f.part('Violin I', 'Violin', [[whole('G3 A3')]])
f.part('Organ', 'Organ', [[whole('C4')], [whole('C3')]])
f.part('Pedal', ('brass.tuba', 'F', 58), [[whole('B0')]])
f.part('Mandolin I', 'Mandolin', [[whole('G3 D4 A4 E5 B5')]])
f.part('Mandolin II', 'Mandolin', [[whole('G3')]])
f.part('Classical Guitar', ('pluck.guitar.nylon-string', 'G8vb', 24), [[whole('C2')]])
f.part('Classical Guitar', ('pluck.guitar.nylon-string', 'G8vb', 24, None, [38, 45, 50, 55, 59, 64]), [[whole('C3')]], tab=True)
f.write('audit-parts.mscx')

f = File(2)
SCORD = text('scord. A3 E4 A4 E5')
f.part('Violin', 'Violin', [[SCORD + whole('A3 E4'), change('Viola') + whole('C3 G3')]])
f.part('Violin T', 'Violin', [[SCORD + whole('A3 E4'), change('Viola') + text('scord. B2 G3 D4 A4') + whole('B2 G3')]])
f.part('Mandolin', 'Mandolin', [[text('Tuning: G D A E') + whole('G3 D4'), change('Tenor Banjo') + whole('C3 C#3')]])
f.part('Guitar', 'Guitar', [[text('6=D') + whole('D2'), change('Steel Guitar', 'Acoustic Guitar') + whole('D2')]])
f.part('Guitar C', 'Guitar', [[text('6=D') + whole('D2'), change('Guitar', 'Guitar C') + whole('D2')]])
f.write('audit-tunings.mscx')

f = File(3)
f.part('Baritone Saxophone', ('wind.reed.saxophone.baritone', 'F', 67, (-12, -21)),
       [[whole('C3'), raw('half', note('C3', TIE % '1/2')) + clef('G', 'G') + raw('half', note('C3', TIE_END % '1/2'))]], clefs=[('F', 'G')])
f.part('Alto Saxophone', ('wind.reed.saxophone.alto', 'G', 65, (-5, -9)), [[whole('C4')]], clefs=[('G', 'F')])
f.part('Flute', 'Flute', [[whole('C4')]], clefs=[('F', 'F')])
f.write('audit-clefs.mscx')

f = File(5)
f.part('Guitar', 'Guitar', [[capo(1) + whole('E5', DIAMOND), whole('E2 B2 E3 G#3 B3 E4'), whole('Eb2'), whole('B5'), whole('C6')]])
f.part('Guitar 5', 'Guitar', [[capo(5) + whole('E2 F2')]])
f.part('Mandolin', 'Mandolin', [[capo(2) + whole('G3 D4 A4 E5'), whole('F#3'), whole('G#6'), whole('G6')]])
f.write('audit-capo.mscx')

f = File(2)
LEAP = raw('half', note('C4'), pre=SLUR) + raw('half', note('Db5'), pre=SLUR_END)
f.part('Trumpet', ('brass.trumpet', 'G', 56), [[whole('G5'), LEAP]])
f.part('Trumpet in Bb', ('brass.trumpet', 'G', 56, (-1, -2)), [[whole('G5')]])
f.write('audit-entrance.mscx')

# the red-rules checks (2026-12-24) after an instrument change: each case twice, "X" as a part of its own and "X 2" after a
# change, which must read the same in bar 2 (test redRulesAfterChange)
PICCOLO = ('brass.trumpet.piccolo', 'G', 56)
INSTR['Contrabass'] = ('strings.contrabass', 'F8vb', 43, None, [28, 33, 38, 43])
f = File(2)
NO_F = text('without F attachment')
for name, inst, bar in (('Trombone', 'Trombone', NO_F + whole('B1')), ('Trombone F', 'Trombone', whole('B1')),
                        ('Eb Tuba', 'Tuba', whole('A0')), ('Contrabass', 'Contrabass', whole('D1 A1')),
                        ('Harp', 'Harp', whole('F4 F#4')), ('Timpani', 'Timpani', whole('C4')),
                        ('Guitar', 'Guitar', text('Tuning: E A D G B E') + whole('E2 F2')), ('Trumpet', 'Trumpet', whole('F3'))):
    f.part(name, inst, [[None, bar]])
    f.part(name + ' 2', 'Flute', [[whole('C5'), change(inst, name) + clef(INSTR[inst][1]) + bar]])
# the piccolo trumpet's four valves are not the trumpet's
f.part('Trumpet 3', PICCOLO, [[text('4 valves') + whole('C5'), change('Trumpet') + whole('F3')]])
f.write('audit-redrules.mscx')
