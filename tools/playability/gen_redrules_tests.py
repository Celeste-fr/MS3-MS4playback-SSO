#!/usr/bin/env python3
"""Write redrules-tests.mscx (tst_playability::redRules): one case per red the audit of 2026-12-24 found unsupported, and next
to it a case that no player can manage and that stays red. 4/4, quarter = 60, one chord a bar unless noted. PLAYABILITY.md,
"Red rules". R red, W dark yellow, N teal, - clean. Pitches sound as named (transposing parts: written, sounding in brackets).

Solo Violin   1 G3 + diamond D5 (open G, octave node of the D string) -     2 D4 + diamond E5 (open D, 5th node on A) -
              3 circle C7 (stop C5, touch F5) N       4 diamond B7 (partial 6 of the E string at 5/6) -
              5 diamond Bb4 (partial 8's node on D) W   6 C5 + diamond C6 (an octave touch) W
              7 G3 B3 D4 G4 rolled W    8 not rolled R   9 diamond F3, below the G string R    10 circle B3 R
              11 circle Ab4 (only the octave of a stopped Ab3, out of reach) R   12 diamond Ab3 (no node, no such harmonic) R
Solo Violin (open G)  1 G3 + diamond G5 (the open G's own 4th partial) -   2 G3 + diamond B4 -   3 G3 + diamond B5 -   4 G3 + diamond D4 -
              5 circle Eb5 (only stop Ab3 + touch Eb4 gives it) W   6 G3 + diamond E4 (the 2/5 node) W
Violins       1 diamond B7 (partial 6, a section) W   2 circle E7 (partial 4 of E; partial 6 of A not needed) -
Viola         1 diamond D7 (partial 8 of D) W   2 circle Bb5 (partial 7 of C) W   (sections: the score has winds; a soloist -)
Cello         1 circle C5 (partial 8 of C) W, the same
Contrabasses  1 diamond F3 (partial 9 of G at 4/9) -   2 circle A5 (partial 9 of G) -   3 D1 + D2 under div. -
              4 D1 + A1 (unis.) W   5 B0 + A1 W   6 Bb0 + F1 W   7 A0 + E1 R   8 circle C2 (a C string's octave) W
              9 D1 + diamond G1 W   10 diamond G1 (partial 6 of the E string, a section) W
Solo Contrabass 1 E1 + F1 (a fifth string, a wide stretch) W   2 diamond G1 (as above, a soloist) -
              3 C1 + Eb1 (both need the one low string) R   4 circle Ab2 (a 5th touched above Db1, out of reach) R
              5 Db1 + diamond Ab1 (the same written out) R   6 F1 + diamond C2 (also a 5th, out of reach) R
              7 C1 + diamond G1, 8 C1 + diamond F1 (an open C string's partials 3 and 4) W   9 D4 + diamond A4 (a 5th in reach) W
Harp          1 F##4 N   2 B0 N, and the C1 string retuned by hand W   3 Cb4 + C5 N   4 G4 Ab4 A4 R
              5 five notes on the upper staff, the left hand free -   6 five over four R   7 A0 R
              8 C#4 held, a quarter D4 with it, then B4 + C5 R    9 the same with E4: C#4 struck as Db4 N
              10 five over a rolled four W   11 Ab7 (G#7) N
Timpani       1 F2 -   6 D2 + F2 (F2 on the 29 inch after all) -   7 C2 W   8 C4 W   9 C#4 W   10 B1 R
              11 E2 held four beats, D2 struck on beat 3 W
Timpani 2     1 D2 + E2, both on the 32 inch W
Accordion     1 F7 W   2 G7 W   3 G#7 R   4 Eb2 R
Guitar        1 E2 + G2, no tuning stated W   2 "6=D": D2 + E2 R   3 the same rolled W
Bass Trombone       1 B1 W   2 D1 W   3 C1 W   4 Bb0 W   5 A0 R   6 G1 -   7 F#1 W
Contrabass Trombone 1 C1 W   2 D#0 R
Tenor Trombone      1 gliss. Bb2-C3 (F attachment) W   2 gliss. F3-C4 W   3 gliss. Bb2-E3 W   4 D1 R   5 B5 W
                    6 C2 W   7 Eb2 W   8 B1 W (no F attachment named)
Tenor Trombone (without F attachment) 1 C2 R   2 B1 R   Tenor Trombone (with F attachment) 1 B1 W   2 C2 -
Tenor Trombone 2    C2 under texts that do not say the part has none, 1 "without trigger"   2 "with or without F attachment"
                    3 "If without F attachment, play an octave higher"   4 "8va if no F attachment"; 5 B1, "without E attachment": all W
Tenor Trombone 3    1 C2, the text "without F attachment" R
Tenor Trombone (with or without F attachment) 1 C2 W   (without E attachment) 1 C2 W, 2 B1 W   (no F trigger) 1 C2 R
Tuba in Eb          1 Eb1 -   2 C#0 R   3 A0 -
Euphonium           1 E1 -   2 Eb1 W   3 Bb0 R   4 C1 W   5 B0 W
Tuba in F           1 Bb0 W   2 F0 R   3 A0 W
Baritone Horn       1 C2 W          Baritone Horn (3 valves) 1 C2 R
Trumpet in C        1 D7 W   2 E3 R          Piccolo Trumpet  1 E3 W
Horn in F           1 B1 [E1] W   2 F1 [Bb0] R   3 Bb1 [Eb1] R
Run: python3 tools/playability/gen_redrules_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability')
TPC = {'C': 14, 'D': 16, 'E': 18, 'F': 13, 'G': 15, 'A': 17, 'B': 19}
PC = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
BARS = 12
REST = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'


def note(name, semis=0, fifths=0, extra=''):
    """a note name, '*' in front for a diamond; semis / fifths: the part sounds that much below the written name"""
    diamond = name[0] == '*'
    name = name.lstrip('*')
    acc = name.count('#') - name[1:].count('b')
    octave = int(name[1:].replace('#', '').replace('b', ''))
    pitch = (octave + 1) * 12 + PC[name[0]] + acc
    tpc = TPC[name[0]] + 7 * acc
    return '<Note>%s%s<pitch>%d</pitch><tpc>%d</tpc>%s</Note>' % (
        extra, '<head>diamond</head>' if diamond else '', pitch - semis, tpc - fifths, '<tpc2>%d</tpc2>' % tpc if semis else '')


def chord(names, dur='whole', circle=False, roll=False, **kw):
    return ('<Chord><durationType>%s</durationType>%s%s%s</Chord>'
            % (dur, '<Articulation><subtype>stringsHarmonic</subtype></Articulation>' if circle else '',
               ''.join(note(n, **kw) for n in names.split()), '<Arpeggio><subtype>0</subtype></Arpeggio>' if roll else ''))


def gliss(a, b):
    start = ('<Spanner type="Glissando"><Glissando><text>gliss.</text></Glissando>'
             '<next><location><fractions>1/2</fractions></location></next></Spanner>')
    end = '<Spanner type="Glissando"><prev><location><fractions>-1/2</fractions></location></prev></Spanner>'
    return ('<Chord><durationType>half</durationType>%s</Chord><Chord><durationType>half</durationType>%s</Chord>'
            % (note(a, extra=start), note(b, extra=end)))


def text(t):
    return '<StaffText><text>%s</text></StaffText>' % t


parts, staves = [], []


def add(name, iid, program, bars, clefs=('G',), chromatic=0, diatonic=0):
    """bars: {bar: xml}, one dict per staff; a bar's xml may be (voice 1, voice 2)"""
    bars = bars if isinstance(bars, list) else [bars]
    head = ('<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>')
    tempo = '' if staves else ('<Tempo><tempo>1</tempo><followText>1</followText>'
                               '<text><sym>metNoteQuarterUp</sym> = 60</text></Tempo>')
    parts.append('<Part>%s<trackName>%s</trackName><Instrument><longName>%s</longName><trackName>%s</trackName>'
                 '<instrumentId>%s</instrumentId>%s<Channel><program value="%d"/></Channel></Instrument></Part>'
                 % (''.join('<Staff id="%d"><StaffType group="pitched"><name>stdNormal</name></StaffType>'
                            '<defaultClef>%s</defaultClef></Staff>' % (i + 1, c) for i, c in enumerate(clefs)),
                    name, name, name, iid,
                    '<transposeDiatonic>%d</transposeDiatonic><transposeChromatic>%d</transposeChromatic>'
                    % (diatonic, chromatic) if chromatic else '', program))
    for c, b in zip(clefs, bars):
        out = []
        for n in range(1, BARS + 1):
            v = b.get(n, REST)
            v = v if isinstance(v, tuple) else (v,)
            pre = ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>' % (c, c)
                   + head + tempo + '<Dynamic><subtype>mf</subtype></Dynamic>') if n == 1 else ''
            out.append('<Measure>%s</Measure>' % ''.join('<voice>%s%s</voice>' % (pre if i == 0 else '', x)
                                                         for i, x in enumerate(v)))
        staves.append(out)


G4 = 'G3 B3 D4 G4'
add('Solo Violin', 'strings.violin', 40, {
    1: chord('G3 *D5'), 2: chord('D4 *E5'), 3: chord('C7', circle=True), 4: chord('*B7'), 5: chord('*Bb4'), 6: chord('C5 *C6'),
    7: chord(G4, roll=True), 8: chord(G4), 9: chord('*F3'), 10: chord('B3', circle=True),
    11: chord('Ab4', circle=True), 12: chord('*Ab3')})
add('Viola', 'strings.viola', 41, {1: chord('*D7'), 2: chord('Bb5', circle=True)}, ('C3',))
add('Cello', 'strings.cello', 42, {1: chord('C5', circle=True)}, ('F',))
add('Contrabasses', 'strings.contrabass', 43, {
    1: chord('*F3'), 2: chord('A5', circle=True), 3: text('div.') + chord('D1 D2'), 4: text('unis.') + chord('D1 A1'),
    5: chord('B0 A1'), 6: chord('Bb0 F1'), 7: chord('A0 E1'), 8: chord('C2', circle=True), 9: chord('D1 *G1'),
    10: chord('*G1')}, ('F',))
HALF = '<Rest><durationType>half</durationType></Rest>'
QUARTER = '<Rest><durationType>quarter</durationType></Rest>'
add('Harp', 'pluck.harp', 46, [
    {1: chord('F##4'), 3: chord('Cb4 C5'), 4: chord('G4 Ab4 A4'), 5: chord('C4 E4 G4 B4 D5'), 6: chord('C4 E4 G4 B4 D5'),
     8: (chord('C#4'), chord('D4', 'quarter') + QUARTER + chord('B4 C5', 'half')),
     9: (chord('C#4'), chord('E4', 'quarter') + QUARTER + chord('B4 C5', 'half')), 10: chord('C4 E4 G4 B4 D5'), 11: chord('Ab7')},
    {2: chord('B0'), 6: chord('C3 E3 G3 B3'), 7: chord('A0'), 10: chord('C3 E3 G3 B3', roll=True)}], ('G', 'F'))
add('Timpani', 'drum.timpani', 47, {
    1: chord('F2', 'quarter') + '<Rest><durationType>quarter</durationType></Rest>' + HALF,
    6: chord('D2 F2'), 7: chord('C2'), 8: chord('C4'), 9: chord('C#4'), 10: chord('B1'),
    11: (chord('E2'), '<location><fractions>1/2</fractions></location>' + chord('D2', 'half'))}, ('F',))
add('Timpani 2', 'drum.timpani', 47, {1: chord('D2 E2')}, ('F',))
add('Accordion', 'keyboard.accordion', 21, [{1: chord('F7'), 2: chord('G7'), 3: chord('G#7'), 4: chord('Eb2')}, {}], ('G', 'F'))
add('Guitar', 'pluck.guitar.nylon-string', 24, {
    1: chord('E2 G2'), 2: text('6=D') + chord('D2 E2'), 3: chord('D2 E2', roll=True)}, ('G8vb',))
add('Bass Trombone', 'brass.trombone.bass', 57, {
    1: chord('B1'), 2: chord('D1'), 3: chord('C1'), 4: chord('Bb0'), 5: chord('A0'), 6: chord('G1'), 7: chord('F#1')}, ('F',))
add('Contrabass Trombone', 'brass.trombone.contrabass', 57, {1: chord('C1'), 2: chord('D#0')}, ('F',))
add('Tenor Trombone', 'brass.trombone.tenor', 57, {
    1: gliss('Bb2', 'C3'), 2: gliss('F3', 'C4'), 3: gliss('Bb2', 'E3'), 4: chord('D1'), 5: chord('B5'),
    6: chord('C2'), 7: chord('Eb2'), 8: chord('B1')}, ('F',))
add('Tuba in Eb', 'brass.tuba', 58, {1: chord('Eb1'), 2: chord('C#0'), 3: chord('A0')}, ('F',))
add('Tuba in F', 'brass.tuba', 58, {1: chord('Bb0'), 2: chord('F0'), 3: chord('A0')}, ('F',))
add('Baritone Horn', 'brass.baritone-horn', 58, {1: chord('C2')}, ('F',))
add('Baritone Horn (3 valves)', 'brass.baritone-horn', 58, {1: chord('C2')}, ('F',))
add('Trumpet in C', 'brass.trumpet.c', 56, {1: chord('D7'), 2: chord('E3')})
add('Piccolo Trumpet', 'brass.trumpet.piccolo', 56, {1: chord('E3')})
FH = dict(semis=7, fifths=1)
add('Horn in F', 'brass.french-horn', 60, {1: chord('B1', **FH), 2: chord('F1', **FH), 3: chord('Bb1', **FH)}, chromatic=-7, diatonic=-4)
add('Violins', 'strings.violin', 40, {1: chord('*B7'), 2: chord('E7', circle=True)})
add('Solo Contrabass', 'strings.contrabass', 43, {1: chord('E1 F1'), 2: chord('*G1'), 3: chord('C1 Eb1'), 4: chord('Ab2', circle=True), 5: chord('Db1 *Ab1'),
    6: chord('F1 *C2'), 7: chord('C1 *G1'), 8: chord('C1 *F1'), 9: chord('D4 *A4')}, ('F',))
add('Euphonium', 'brass.euphonium', 58, {1: chord('E1'), 2: chord('Eb1'), 3: chord('Bb0'), 4: chord('C1'), 5: chord('B0')}, ('F',))
add('Tenor Trombone (without F attachment)', 'brass.trombone.tenor', 57, {1: chord('C2'), 2: chord('B1')}, ('F',))
add('Tenor Trombone (with F attachment)', 'brass.trombone.tenor', 57, {1: chord('B1'), 2: chord('C2')}, ('F',))
add('Solo Violin (open G)', 'strings.violin', 40, {
    1: chord('G3 *G5'), 2: chord('G3 *B4'), 3: chord('G3 *B5'), 4: chord('G3 *D4'), 5: chord('Eb5', circle=True), 6: chord('G3 *E4')})
add('Tenor Trombone 2', 'brass.trombone.tenor', 57, {
    1: text('without trigger') + chord('C2'), 2: text('with or without F attachment') + chord('C2'),
    3: text('If without F attachment, play an octave higher') + chord('C2'), 4: text('8va if no F attachment') + chord('C2'),
    5: text('without E attachment') + chord('B1')}, ('F',))
add('Tenor Trombone 3', 'brass.trombone.tenor', 57, {1: text('without F attachment') + chord('C2')}, ('F',))
add('Tenor Trombone (with or without F attachment)', 'brass.trombone.tenor', 57, {1: chord('C2')}, ('F',))
add('Tenor Trombone (without E attachment)', 'brass.trombone.tenor', 57, {1: chord('C2'), 2: chord('B1')}, ('F',))
add('Tenor Trombone (no F trigger)', 'brass.trombone.tenor', 57, {1: chord('C2')}, ('F',))

body = ''.join('<Staff id="%d">%s</Staff>\n' % (i + 1, ''.join(b)) for i, b in enumerate(staves))
path = os.path.join(OUT, 'redrules-tests.mscx')
with open(path, 'w') as f:
    f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n<programVersion>3.6.2</programVersion>\n'
            '<Score>\n<Division>480</Division>\n' + ''.join(parts) + '\n' + body + '</Score>\n</museScore>\n')
print('wrote', os.path.relpath(path))
