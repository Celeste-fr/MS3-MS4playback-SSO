# W2 (woodwinds) and B1 (brass): register x dynamic rules, the owner's approved spec SPEC-w2b1.md
# (2026-10-09; decisions D9-D27, readings RD11 RD12 RD19 RD20 RD21 RD38 RD40). The data file of
# gen_winds_dyn.py, which writes libmscore/playabilitywindsdyn.h. Every pitch is the spec's; every
# band includes both ends. The texts are the code's own words: book and page, never a quote (this
# repository is public), but for the few words B1-TPT-HIGH shows, as the owner asked (2026-12-26). One set of numbers for a section and a single player: no source gives
# separate ones (owner decisions D28-D32, 2026-10-10), so every mark says "solo and section" and nothing
# detects a2 or doubling.
#
# Fields:
#   id           the spec's id
#   instruments  MuseScore instrument ids (playabilitywinds.h keys, as windResolve gives them)
#   pitch        'sounding' or 'written' (written = sounding - the WindData transposition)
#   lo, hi       the band's ends, spelled names (C4 = MIDI 60); hi None = no top ("and up")
#   check        optional: the other spelling of the band the spec gives, verified against the
#                transposition: ('written', lo, hi) or ('written below', name)
#   level        'soft' (pp or softer), 'p/mp' (exactly p or mp), 'fff' (fff or louder), 'any'
#   kind         'warning' / 'red' (a mark on the note and a row) or 'note' (panel only)
#   text         what the row or the panel says
#   source       book and page
#   group        optional: 'dynamic' (default, rows of kind "dynamic") or 'register' (a register row at every level,
#                kind "register": the saxophone altissimo SX rows, research/plan-sax-recorders-v2.md, owner-approved
#                2026-12-22)
#   run          optional: True = one row per run of the same written note repeated in a voice (every note is
#                still marked), as the guitar's G4 (lead-alto parts repeat these notes)

SAXOPHONES = ['sopranino-saxophone', 'soprano-saxophone', 'alto-saxophone', 'tenor-saxophone', 'saxophone',
              'baritone-saxophone', 'bass-saxophone']
TRUMPETS = ['trumpet', 'bb-trumpet', 'c-trumpet']          # C and Bb only; not cornet, flugelhorn (D27)

RULES = [
    # marks
    dict(id='W2-FL-HIGH', instruments=['flute'], pitch='sounding', lo='B6', hi='D7', level='soft', kind='warning',
         text='flute B6-D7 is hard to play pp or softer (solo and section)', source='Sevsay p. 75; Kennan & Grantham p. 77'),
    dict(id='W2-OB-LOW-A', instruments=['oboe'], pitch='sounding', lo='Bb3', hi='D4', level='p/mp', kind='warning',
         text='oboe Bb3-D4 is hard to play p or mp (solo and section)', source='Blatter p. 100'),
    dict(id='W2-OB-LOW-B', instruments=['oboe'], pitch='sounding', lo='Bb3', hi='D4', level='soft', kind='red',
         text='oboe Bb3-D4 cannot be played pp or softer (solo and section)', source='Blatter p. 100, Ex. 3.34'),
    dict(id='W2-OB-LOW-C', instruments=['oboe'], pitch='sounding', lo='Eb4', hi='F4', level='soft', kind='warning',
         text='oboe Eb4-F4 is hard to play pp or softer (solo and section)', source='Adler p. 195'),
    dict(id='W2-OB-HIGH', instruments=['oboe'], pitch='sounding', lo='F6', hi='A6', level='fff', kind='red',
         text='oboe F6-A6 cannot be played fff or louder (solo and section)', source='Sevsay p. 78'),
    dict(id='W2-BSN-LOW', instruments=['bassoon'], pitch='sounding', lo='Bb1', hi='F2', level='soft', kind='warning',
         text='bassoon Bb1-F2 is hard to play pp or softer (solo and section)', source='Adler p. 222'),
    dict(id='W2-SAX-LOW-A', instruments=SAXOPHONES, pitch='written', lo='Bb3', hi='F4', level='p/mp', kind='warning',
         text='saxophone written Bb3-F4 is hard to play p or mp (solo and section)', source='Blatter p. 127'),
    # F1 (plan-sax-recorders-v2, 2026-12-22): dark yellow, not red. Blatter p. 127 names who can attack these notes
    # softly (exceptional players; baritone and bass more controlled in the lowest fifth); Adler p. 218 has most players
    # finding the very bottom hard to play softly; Kennan & Grantham p. 344 ("difficult") covers only the bottom two or
    # three semitones of the soprano, alto and tenor. None says no player can.
    dict(id='W2-SAX-LOW-B', instruments=SAXOPHONES, pitch='written', lo='Bb3', hi='F4', level='soft', kind='warning',
         text='saxophone written Bb3-F4: a soft attack is very hard; only exceptional players manage it pp or softer (solo and section)',
         source='Blatter p. 127; Adler p. 218'),
    dict(id='B1-HN-HIGH', instruments=['horn'], pitch='sounding', lo='D5', hi='F5', check=('written', 'A5', 'C6'),
         level='soft', kind='warning',
         text='horn D5-F5 (written A5-C6) is hard to play pp or softer (solo and section); doubling the line in unison within the section helps',
         source='Sevsay p. 97; Kennan & Grantham p. 129; doubling: Blatter p. 151, Kennan & Grantham p. 132'),
    dict(id='B1-TPT-HIGH', instruments=TRUMPETS, pitch='written', lo='B5', hi='D6', level='soft', kind='warning',
         # dark yellow since 2026-12-26 (the owner; replaces D16 / D17 for this rule only: the other D16 reds stay)
         text='trumpet written B5-D6 is very hard to play pp or softer (solo and section): "practically impossible" (Sevsay p. 120), '
              '"difficult to play a true pianissimo" (Sevsay p. 102), but possible, "Although difficult", for entrances (Blatter p. 161)',
         source='band Adler p. 332'),
    dict(id='B1-TPT-LOW', instruments=TRUMPETS, pitch='written', lo='F#3', hi='B3', level='soft', kind='warning',
         text='trumpet written F#3-B3 is hard to play pp or softer (solo and section)', source='Adler p. 332; Sevsay p. 102'),
    # SX saxophone altissimo (plan-sax-recorders-v2 section 2, owner-approved 2026-12-22): register rows at every level,
    # dark yellow only (the books disagree how far up the altissimo goes: Kennan & Grantham p. 343, Sevsay p. 87, Blatter
    # p. 126). Written pitch (writtenTranspose: the part's own transposition). Precedence by instrument lists: soprano and
    # baritone take G6-C7 from SX4, sopranino / bass / contrabass have their own rows from E6 / F#6.
    dict(id='SX1-FSHARP', instruments=['soprano-saxophone', 'alto-saxophone', 'tenor-saxophone', 'saxophone', 'baritone-saxophone'],
         pitch='written', lo='F#6', hi='F#6', level='any', kind='warning', group='register', run=True,
         text='written F#6 needs the optional high F# key, else an altissimo fingering; Kennan & Grantham list the key for soprano, alto and tenor only (solo and section)',
         source='Kennan & Grantham p. 343'),
    dict(id='SX2-ALT-LOW', instruments=['alto-saxophone', 'tenor-saxophone', 'saxophone'],
         pitch='written', lo='G6', hi='C7', level='any', kind='warning', group='register', run=True,
         text='altissimo, written G6-C7: playable by most professional and many advanced student players (solo and section)',
         source='Kennan & Grantham p. 343'),
    dict(id='SX3-ALT-HIGH', instruments=['alto-saxophone', 'tenor-saxophone', 'saxophone', 'baritone-saxophone', 'soprano-saxophone'],
         pitch='written', lo='C#7', hi=None, level='any', kind='warning', group='register',
         text='altissimo above written C7: extremely difficult; only for players known to have these notes (solo and section)',
         source='Kennan & Grantham p. 343; Sevsay p. 87'),
    dict(id='SX4-SOP', instruments=['soprano-saxophone'],
         pitch='written', lo='G6', hi='C7', level='any', kind='warning', group='register',
         text='soprano saxophone altissimo, written G6 and up: used only by virtuoso soloists (solo and section)',
         source='Kennan & Grantham p. 343'),
    # derived: Sevsay p. 87 gives every size the same written range and fingering; Kennan & Grantham p. 343 does not name
    # the baritone (more marks, never fewer)
    dict(id='SX4-BAR', instruments=['baritone-saxophone'],
         pitch='written', lo='G6', hi='C7', level='any', kind='warning', group='register',
         text='baritone saxophone altissimo, written G6 and up: Kennan & Grantham p. 343 grades the altissimo for soprano, alto and tenor only (solo and section)',
         source='Sevsay p. 87; Kennan & Grantham pp. 343-344'),
    dict(id='SX5-SOPRANINO', instruments=['sopranino-saxophone'],
         pitch='written', lo='E6', hi=None, level='any', kind='warning', group='register',
         text='above the sopranino\'s keys (written Eb6): altissimo only, rarely asked (solo and section)',
         source='Kennan & Grantham p. 357 n. 1; Blatter p. 126 n. 28, Ex. 3.74g'),
    dict(id='SX6-BASS', instruments=['bass-saxophone'],
         pitch='written', lo='E6', hi=None, level='any', kind='warning', group='register',
         text='above most bass saxophones\' keys (written Eb6) (solo and section)',
         source='Kennan & Grantham p. 357 n. 1, p. 343'),
    dict(id='SX7-CONTRABASS', instruments=['contrabass-saxophone'],
         pitch='written', lo='F#6', hi=None, level='any', kind='warning', group='register',
         text='contrabass saxophone above written F6: the books disagree whether it plays altissimo (solo and section)',
         source='Sevsay p. 87; Blatter p. 126 n. 28'),
    # panel notes (no mark)
    dict(id='W2-FL-LOW', instruments=['flute'], pitch='sounding', lo='B3', hi='B4', level='any', kind='note',
         text='low flute: weak and easily covered, only effective solo or with light accompaniment; ff hardly possible',
         source='Blatter p. 91; Sevsay p. 120; Adler p. 180'),
    dict(id='W2-PIC-LOW', instruments=['piccolo'], pitch='sounding', lo='D5', hi='E6', check=('written', 'D4', 'E5'),
         level='any', kind='note',
         text='low piccolo: too weak to be heard in a tutti, only effective solo or with light accompaniment', source='Kennan & Grantham p. 80; Adler p. 180'),
    dict(id='W2-AFL-LOW', instruments=['alto-flute'], pitch='sounding', lo='G3', hi='F4', check=('written below', 'B4'),
         level='any', kind='note', text='low alto flute: only effective solo or with light accompaniment', source='Blatter p. 92; Adler p. 180'),
    dict(id='W2-ECL-TOP', instruments=['eb-clarinet'], pitch='sounding', lo='Ab6', hi='C7', check=('written', 'F6', 'A6'),
         level='any', kind='note', text='top Eb clarinet: dynamics may be limited; shrill when loud',
         source='Adler p. 211; Blatter p. 110'),
    dict(id='W2-BSN-TOP', instruments=['bassoon'], pitch='sounding', lo='Ab4', hi='Eb5', level='any', kind='note',
         text='high bassoon does not project: only effective solo or with light accompaniment', source='Adler p. 222; Adler p. 180'),
]
