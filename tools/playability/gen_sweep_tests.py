#!/usr/bin/env python3
"""Write the scores of tst_playability::sweep* : the false-alarm causes of the 500-score sweep of 2026-12-24, one small score per
cause, each with a case that must stay marked (PLAYABILITY.md, "False alarms from the 500-score sweep"). 4/4, quarter = 60, mf at
the start unless noted. Pitches sound as named. Run: python3 tools/playability/gen_sweep_tests.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'mtest', 'libmscore', 'playability')
TPC = {'C': 14, 'D': 16, 'E': 18, 'F': 13, 'G': 15, 'A': 17, 'B': 19}
PC = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
REST = '<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>'
QUARTER = '<Rest><durationType>quarter</durationType></Rest>'
HALF = '<Rest><durationType>half</durationType></Rest>'


def note(name, inner=''):
    acc = name.count('#') - name[1:].count('b')
    octave = int(name[1:].replace('#', '').replace('b', ''))
    return '<Note>%s<pitch>%d</pitch><tpc>%d</tpc></Note>' % (inner, (octave + 1) * 12 + PC[name[0]] + acc, TPC[name[0]] + 7 * acc)


def chord(names, dur='whole', pre='', post='', inner=''):
    """pre: xml before the notes (small, grace, visible ...), post: after them (arpeggio), inner: in every note"""
    return '<Chord><durationType>%s</durationType>%s%s%s</Chord>' % (dur, pre, ''.join(note(n, inner) for n in names.split()), post)


def text(t):
    return '<StaffText><text>%s</text></StaffText>' % t


def part(name, iid, program, staves, clefs=('G',), chromatic=0, diatonic=0, drums=False, dyn='<Dynamic><subtype>mf</subtype></Dynamic>'):
    """staves: per staff a list of bars; a bar is xml or (voice 1, voice 2)"""
    return dict(name=name, iid=iid, program=program, staves=staves, clefs=clefs, chromatic=chromatic, diatonic=diatonic, drums=drums, dyn=dyn)


def write(fname, parts):
    heads, body, sid = [], [], 0
    bars = max(len(s) for p in parts for s in p['staves'])
    for p in parts:
        stype = ('<StaffType group="percussion"><name>perc5Line</name></StaffType>' if p['drums']
                 else '<StaffType group="pitched"><name>stdNormal</name></StaffType>')
        heads.append('<Part>%s<trackName>%s</trackName><Instrument><longName>%s</longName><trackName>%s</trackName>'
                     '<instrumentId>%s</instrumentId>%s%s<Channel><program value="%d"/></Channel></Instrument></Part>'
                     % (''.join('<Staff id="%d">%s<defaultClef>%s</defaultClef></Staff>' % (i + 1, stype, c)
                                for i, c in enumerate(p['clefs'])), p['name'], p['name'], p['name'], p['iid'],
                        '<transposeDiatonic>%d</transposeDiatonic><transposeChromatic>%d</transposeChromatic>'
                        % (p['diatonic'], p['chromatic']) if p['chromatic'] else '',
                        '<useDrumset>1</useDrumset>' if p['drums'] else '', p['program']))
        for c, b in zip(p['clefs'], p['staves']):
            sid += 1
            out = []
            for n in range(bars):
                v = b[n] if n < len(b) else REST
                v = v if isinstance(v, tuple) else (v,)
                pre = ('<Clef><concertClefType>%s</concertClefType><transposingClefType>%s</transposingClefType></Clef>'
                       '<KeySig><accidental>0</accidental></KeySig><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>%s%s'
                       % (c, c, '' if sid > 1 else '<Tempo><tempo>1</tempo><followText>1</followText><text><sym>metNoteQuarterUp</sym>'
                          ' = 60</text></Tempo>', p['dyn'])) if n == 0 else ''
                out.append('<Measure>%s</Measure>' % ''.join('<voice>%s%s</voice>' % (pre if i == 0 else '', x) for i, x in enumerate(v)))
            body.append('<Staff id="%d">%s</Staff>\n' % (sid, ''.join(out)))
    with open(os.path.join(OUT, fname), 'w') as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<museScore version="3.02">\n<programVersion>3.6.2</programVersion>\n'
                '<Score>\n<Division>480</Division>\n' + ''.join(heads) + '\n' + ''.join(body) + '</Score>\n</museScore>\n')
    print('wrote', fname)


# 1. sweep-hands: G4 + E5 over C2 + C3. A hand text at the wrong staff's chord puts both in one hand: red, one bar for each form
# (LEFT over the upper staff, RIGHT over the lower), which also shows that it is read. Then clean: "m.g." at the lower staff;
# "m.d." at the chord before (nobody writes where it ends); "m.g." on the upper staff in the bar before; "L. H. Smith", no hand
LEFT = ['m.g.', '(m.g.)', 'm. g.', 'MG', 'm.g. très en dehors', 'l.H.', 'linke Hand', 'left hand', 'mano sinistra', 'la main gauche', 'm.s.']
RIGHT = ['m.d.', 'r.H.', 'rechte Hand', 'Right hand', 'la mano destra', 'main droite']


def hands():
    up, down = chord('G4 E5', 'quarter'), chord('C2 C3', 'quarter')
    bars = [(QUARTER + text(t) + up + HALF, QUARTER + down + HALF) for t in LEFT]
    bars += [(QUARTER + up + HALF, QUARTER + text(t) + down + HALF) for t in RIGHT]
    bars += [(QUARTER + up + HALF, QUARTER + text('m.g.') + down + HALF),
             (QUARTER + up + HALF, text('m.d.') + chord('G3', 'quarter') + down + HALF),
             (text('m.g.') + chord('G3', 'quarter') + QUARTER + HALF, REST),
             (QUARTER + up + HALF, QUARTER + down + HALF),
             (QUARTER + text('L. H. Smith') + up + HALF, QUARTER + down + HALF)]
    write('sweep-hands.mscx', [part('Piano', 'keyboard.piano', 0, [[b[0] for b in bars], [b[1] for b in bars]], ('G', 'F'))])


# 2. sweep-cue: 1 a cue (small, playback off, a rest in the other voice): clean   2 the same notes small only: marked
# 3 playback off only: marked   4 small and silent over a played voice (an ossia): marked   5 a cue with a grace note: clean.
# sweep-cue-solo: bar 1 in a score of one part, which has nobody to quote: marked
SMALL, SILENT = '<small>1</small>', '<play>0</play>'


def cue():
    def bars(names, played):
        return [(REST, chord(names, pre=SMALL, inner=SILENT)), (REST, chord(names, pre=SMALL)), (REST, chord(names, inner=SILENT)),
                (chord(played), chord(names, pre=SMALL, inner=SILENT)),
                (REST, chord(names, '16th', pre=SMALL + '<grace16/>', inner=SILENT) + chord(names, pre=SMALL, inner=SILENT))]
    timpani = part('Timpani', 'drum.timpani', 47, [bars('B1', 'D3')], ('F',))
    write('sweep-cue.mscx', [timpani, part('Violin', 'strings.violin', 40, [bars('G3 D4 A4 E5 G5', 'A4')]),
                             part('Trombone', 'brass.trombone', 57, [bars('D1 B0', 'D3')], ('F',))])
    write('sweep-cue-solo.mscx', [timpani])


# 3. sweep-trumpets: per part, the sounding notes of bars 1-4. F, D, E flat and E: the first two are below the written F#3 of their
# own key but on the B flat trumpet: clean; the third is on neither (below both, or between its F#3 and
# the pedal tones): red. In B flat and in C the written F#3 stays the limit
def trumpets():
    def one(name, iid, chromatic, diatonic, notes):
        return part(name, iid, 56, [[chord(n) for n in notes.split()]], chromatic=chromatic, diatonic=diatonic)
    write('sweep-trumpets.mscx', [
        one('Trompete 1 in F', 'brass.cornet.soprano', 5, 3, 'A3 E3 D2 C5'),
        one('2 Trompetten (in D)', 'brass.trumpet.d', 2, 1, 'G3 E3 Eb3 C5'),
        one('Trumpet in Eb', 'brass.trumpet', 3, 2, 'G#3 F3 D2 C5'),
        one('Trumpet in A', 'brass.trumpet', -3, -2, 'E3 Eb3 D3 C5'),
        one('Trumpet in Bb', 'brass.trumpet.bflat', -2, -1, 'E3 F3 Eb3 C5'),
        one('Trumpet in C', 'brass.trumpet.c', 0, 0, 'F#3 G3 F3 C5')])


# 4. sweep-englishhorn: D4 at pp, all on the oboe's id. The English
# horns, by their names, have no low-oboe rows; "Oboe" and "Oboe II (anche Corno Inglese)" keep them
def englishhorn():
    write('sweep-englishhorn.mscx', [
        part(n, 'wind.reed.oboe', 68, [[chord('D4')]], chromatic=c, diatonic=d, dyn='<Dynamic><subtype>pp</subtype></Dynamic>')
        for n, c, d in (('Cors anglais', -7, -4), ('English Horn', 0, 0), ('Corno inglese', -7, -4), ('Englischhorn', -7, -4),
                        ('Oboe', 0, 0), ('Oboe II (anche Corno Inglese)', 0, 0))])


# 5. sweep-rolls, a piano: 17 semitones in one hand, with no better way to share the chord. 1 as struck: red   2 a hidden copy in
# voice 2 carries the arpeggio: clean   3 the grace notes C3 G3 F4 in voice 1, the chord in voice 2: clean   4 one grace chord of the
# same notes: red (nothing rolled)   5 grace notes on two of the three notes: red   6 the upper staff's lower notes rolled in voice 2,
# two notes of the right hand on the lower staff: clean   7 the same not rolled: red
HIDDEN = '<visible>0</visible>'
ROLL = '<Arpeggio><subtype>0</subtype></Arpeggio>'


def rolls():
    grace = ''.join(chord(n, '32nd', pre='<grace32/>') for n in ('C3', 'G3', 'F4'))
    hi, wide = 'E5 G5 C6 E6', 'C3 G3 F4'
    top = [chord('Ab4 Db5 F5 Ab5 Db6'), (chord('Ab4 Db5 F5 Ab5 Db6'), chord('Ab4 Db5 F5 Ab5 Db6', inner=HIDDEN, post=ROLL)),
           chord(hi), chord(hi), chord(hi), (chord('B4 D5'), chord('D4 F#4 A4', post=ROLL)), (chord('B4 D5'), chord('D4 F#4 A4'))]
    low = [chord('Db3 Ab3 Db4'), chord('Db3 Ab3 Db4'), (grace + chord('E5', '16th') + '<Rest><durationType>16th</durationType></Rest>'
           '<Rest><durationType>eighth</durationType></Rest>' + QUARTER + HALF, chord(wide)),
           (chord(wide, '32nd', pre='<grace32/>') + chord(wide)),
           (chord('C3', '32nd', pre='<grace32/>') + chord('G3', '32nd', pre='<grace32/>') + chord(wide)),
           (chord('A3 B3'), chord('D2 A2 D3')), (chord('A3 B3'), chord('D2 A2 D3'))]
    write('sweep-rolls.mscx', [part('Piano', 'keyboard.piano', 0, [top, low], ('G', 'F'))])


# 6. sweep-dynamics, an oboe's D4: 1 p played at 38 (the pp tier's velocities): dark yellow   2 pp at 60: red   3 "p dolce" at 38: dark
# yellow   4 a dynamic with words only, at 38: red, by its velocity
def dynamics():
    def dyn(kind, velocity, words=''):
        return '<Dynamic><subtype>%s</subtype><velocity>%d</velocity>%s</Dynamic>' % (kind, velocity, '<text>%s</text>' % words if words else '')
    write('sweep-dynamics.mscx', [part('Oboe', 'wind.reed.oboe', 68, [[
        dyn('p', 38) + chord('D4'), dyn('pp', 60) + chord('D4'), dyn('p', 38, '<sym>dynamicPiano</sym> dolce') + chord('D4'),
        dyn('other-dynamics', 38, 'quasi niente') + chord('D4')]], dyn='')])


# 7. sweep-organ, two staves on the piano's instrument, after Reger: 1 D4 G4 B4 G5 over G2 B3: no two hands reach it, but the feet
# take G2. "Organ": clean, "Piano": red   2 A4, above the pedals,
# D6 and G7, a 10th and more apart: red for both
def organ():
    top, low = [chord('G4 B4 G5'), chord('D6 G7')], [chord('G2 B3 D4'), chord('A4')]
    write('sweep-organ.mscx', [part(n, 'keyboard.piano', 0, [top, low], ('G', 'F')) for n in ('Organ', 'Piano')])


# 8. sweep-names, instruments guessed from their MIDI program against the part's name. CLASH: the note is impossible or marked on the
# guessed instrument, and the part has no row of its rules. KEEP: names that say nothing, name the instrument, or a size it has:
# the same note stays red. "Part 3": a percussion staff whose name says nothing
CLASH = [('Snare Drum', 'brass.cornet.soprano', 'E3', True), ('Ophicleide', 'brass.cornet.soprano', 'E3', False),
         ('Part 3', 'brass.trumpet', 'E3', True), ('Capelle', 'drum.timpani', 'G4', False),
         ('テューバフォン', 'drum.timpani', 'B1', False), ('Tenor II', 'brass.trumpet', 'E3', False), ('Soprano', 'drum.timpani', 'G4', False),
         ('Vln 1', 'wind.reed.oboe', 'D4', False), ('Euphonium', 'brass.french-horn', 'Bb0', False), ('Guitar', 'pluck.harp', 'A0', False)]
KEEP = [('MusicXML Part', 'brass.cornet.soprano', 'E3'), ('Midi_57', 'brass.trumpet', 'E3'), ('Solo', 'drum.timpani', 'B1'),
        ('Pauke, Percussion', 'drum.timpani', 'B1'), ('Percussion', 'drum.timpani', 'B1'), ('Cornetta', 'brass.cornet.soprano', 'E3'),
        ('Trombe e Timpani', 'drum.timpani', 'B1'), ('Trombone II o Voce', 'brass.trombone', 'D1'), ('Bass', 'brass.trombone', 'A0'),
        ('Basso', 'brass.tuba', 'D-1'), ('Solo Arpa', 'pluck.harp', 'A0')]


# sweep-change: a part named Timpani that changes to an oboe in bar 2: D4 at pp there is red, whatever the part's name
def change():
    to = ('<InstrumentChange><Instrument id="oboe"><longName>Timpani</longName><trackName>Oboe</trackName><instrumentId>wind.reed.oboe'
          '</instrumentId><Channel><program value="68"/></Channel></Instrument><text>To Oboe</text></InstrumentChange>')
    write('sweep-change.mscx', [part('Timpani', 'drum.timpani', 47, [[chord('C3'), to + chord('D4')]], ('F',), dyn='<Dynamic><subtype>pp</subtype></Dynamic>')])


def names():
    pp = '<Dynamic><subtype>pp</subtype></Dynamic>'
    write('sweep-names.mscx', [part(n, i, 0, [[chord(p)]], drums=d, dyn=pp) for n, i, p, d in CLASH]
          + [part(n, i, 0, [[chord(p)]], dyn=pp) for n, i, p in KEEP])


hands()
cue()
trumpets()
englishhorn()
rolls()
dynamics()
organ()
names()
change()
