//=============================================================================
//  MusE Score
//  Linux Music Score Editor
//
//  Copyright (C) 2002-2009 Werner Schweer and others
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program; if not, write to the Free Software
//  Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
//=============================================================================

#ifndef __SEQ_H__
#define __SEQ_H__

#include "libmscore/rendermidi.h"
#include "libmscore/sequencer.h"
#include "libmscore/fraction.h"
#include "libmscore/fifo.h"
#include "libmscore/midisync.h"
#include "libmscore/playstart.h"
#include "libmscore/notepreview.h"

#include "audio/midi/event.h"
#include "audiodrivers/driver.h"
#include "liveclipmodel.h"
#include "renderahead.h"

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <vector>

class QTimer;

namespace Ms {

class Note;
class MasterScore;
class Score;
class Painter;
class Measure;
class Fraction;
class Driver;
class Part;
class Channel;
class ScoreView;
class MasterSynthesizer;
class Segment;
enum class POS : char;

//---------------------------------------------------------
//   SeqMsg
//    message format for gui -> sequencer messages
//---------------------------------------------------------

enum class SeqMsgId : char {
      NO_MESSAGE,
      TEMPO_CHANGE,
      PLAY, SEEK,
      ALL_NOTE_OFF,
      MIDI_INPUT_EVENT,

      INDEPENDENT_METRONOME_ENABLED,
      INDEPENDENT_METRONOME_BPM,
      INDEPENDENT_METRONOME_TIME_SIGNATURE,
      INDEPENDENT_METRONOME_FOLLOW,
      INDEPENDENT_METRONOME_ACCENTS,
      METRONOME_GAIN
      };

struct SeqMsg {
      SeqMsgId id;
      union {
            int intVal;
            qreal realVal;
            };
      int intVal2 { 0 };
      NPlayEvent event;

      SeqMsg() {}
      SeqMsg(SeqMsgId _id, int val) : id(_id), intVal(val) {}
      SeqMsg(SeqMsgId _id, int val, int val2) : id(_id), intVal(val), intVal2(val2) {}
      SeqMsg(SeqMsgId _id, qreal val) : id(_id), realVal(val) {}
      SeqMsg(SeqMsgId _id, const NPlayEvent& e) : id(_id), event(e) {}
      };

//---------------------------------------------------------
//   SeqMsgFifo
//---------------------------------------------------------

static const int SEQ_MSG_FIFO_SIZE = 1024*8;

class SeqMsgFifo : public FifoBase {
      SeqMsg messages[SEQ_MSG_FIFO_SIZE];

   public:
      SeqMsgFifo();
      virtual ~SeqMsgFifo()     {}
      void enqueue(const SeqMsg&);        // put object on fifo
      SeqMsg dequeue();                   // remove object from fifo
      };

// this are also the jack audio transport states:
enum class Transport : char {
      STOP=0,
      PLAY=1,
      STARTING=3,
      NET_STARTING=4
      };

//---------------------------------------------------------
//   Seq
//    sequencer
//
//   Render ahead (branch render-ahead, 2026-10-31; the owner approved: his live playback sometimes turned into noise
//   under memory / CPU load, the export of the same score clean; renderahead.h is the engine)
//    [soundlibrary] renderAhead ms (500; MS_RENDER_AHEAD wins), read when the audio device starts (Seq::init: start,
//    a change in Preferences › I/O). 0: the audio callback renders each block itself (processDirect), as before, not
//    a line of it changed. > 0: one producer thread (realtime priority: MMCSS "Pro Audio" / SCHED_FIFO, as the
//    helper processes' audio thread; never in a kheap LoadScope) runs processDirect for every lead block: every
//    synth, effect and hosted plug-in (in-process or the helpers' post / collect) is processed there while the play
//    leads, the callback copying finished frames (process); stopped and in a play without a lead the callback renders
//    each block itself (produceAhead on its own thread, one thread at a time: RenderAhead::_renderMutex). Blocks are the callback's own frame count, so the same events
//    fall on the same frames and the audio is sample-identical (null-tested, NOTES / HANDOFF › Render ahead).
//      lead     while playing (a block rendered with state PLAY) the producer keeps up to renderAhead ms queued; a
//               play leads only when nothing leaves MuseScore with its own timing (MIDI out, MIDI sync, Live plays
//               the score, a Live track, JACK: _raEligible, decided at Play's start), else it plays as stopped
//      stopped  no lead: the callback renders its block itself, as direct (it used to ask the producer and wait up
//               to 90 % of its budget: a producer woken late made that block silent, the owner's chopped playback with
//               MIDI out set, 2026-11-23; the VM: WASAPI + MIDI out, ~4.5 % of blocks silent, direct none):
//               a clicked or entered note (playNotes, sendEvent: CLAUDE.md › Clicked / entered notes, stopped only)
//               and MIDI input sound at the same callback as before. Playing, a click plays 3.6's click, as before,
//               heard renderAhead later (note entry doesn't run while playing)
//      start    Play's first block is heard once renderAhead ms are queued (prefill): the start waits up to the time
//               it takes to render that much
//      flush    a seek while playing, Stop (Seq::stop: _raUserStop), a device change: what was rendered ahead is
//               dropped unheard and the lead built again. A loop's restart ('3', '4': _continuousSeek) and the
//               score's end don't: what was rendered before them is still heard. renderAgainPlaying (a track delay,
//               level, lane, Mixer or edit while playing) and the Play Panel's tempo take effect where the producer
//               is: heard renderAhead ms later, nothing cut beyond what the swap itself cuts
//      heard    the cursor, the marked notes, the Play Panel's time and Stop's position follow what the callback has
//               output (heardFrame, RenderAhead::heardFrame), not what is rendered; a seek's marks wait until its
//               jump is heard (_guiPosPending); processDirect's stop / start messages are sent when their block is
//               heard (toGuiRT)
//      underrun the producer too slow for longer than the lead: silence, never a repeat of old audio, counted as
//               late; then prefill again
//    Exports and the offline renders don't use Seq::process: unchanged
//
//   Playback couldn't keep up (the same branch): every driver's callback (process) counts, while playback is heard,
//   each callback that took longer than its frames last, ran out of rendered audio (render ahead), or that the device
//   says ran out (PortAudio's output underflow). Three such within one second (an isolated late block is one click:
//   the VM saw 1-5 scattered ones a minute, build 483; the owner's noise is a run) show, once per play, "Playback
//   couldn't keep up: audio was late %n time(s). Other programs may be using the CPU or memory." in the status bar;
//   at the stop a line in the library's "load times.log" when any was late (lateSummary)
//---------------------------------------------------------

class Seq : public QObject, public Sequencer {
      Q_OBJECT

      mutable QMutex mutex;

      MasterScore* cs;
      ScoreView* cv;
      bool running;                       // true if sequencer is available
      Transport state;                    // STOP, PLAY, STARTING=3
      bool inCountIn;
                                          // When we begin playing count in, JACK should play the ticks, but shouldn't run
                                          // JACK Transport to prevent playing in other applications. Before playing
                                          // count in we have to disconnect from JACK Transport by switching to the fake transport.
                                          // Also we save current preferences.useJackTransport value to useJackTransportSavedFlag
                                          // to restore it when count in ends. After this all applications start playing in sync.
      bool useJackTransportSavedFlag;
      int maxMidiOutPort;                 // Maximum count of midi out ports in all opened scores
      Fraction prevTimeSig;
      double prevTempo;

      bool oggInit;
      bool playlistChanged;

      SeqMsgFifo toSeq;
      SeqMsgFifo fromSeq;
      Driver* _driver;
      MasterSynthesizer* _synti;

      double meterValue[2];
      double meterPeakValue[2];
      int peakTimer[2];

      EventMap events;                    // playlist for playback mode
      EventMap::const_iterator eventsEnd;
      EventMap renderEvents;              // event list that is rendered in background
      RangeMap renderEventsStatus;
      MidiRenderer midi;
      QFuture<void> midiRenderFuture;
      // a clicked or entered note as playback plays it (playNotes, libmscore/notepreview.h: a renderer of its own,
      // not midi, the background render's) and the note-offs of the notes a click started (stopNotes sends them)
      NotePreview::Previewer _preview;
      std::vector<NPlayEvent> _previewOffs;
      // the Mixer for sound library parts (soundlibrary.h: PartMix): their routes (MIDI out; the
      // hosted plug-ins' slots are the host's), found again at each start or when stale, and the
      // CC7 / CC10 / CC91 / CC93 values last sent on each route over MIDI out (only changes are sent)
      std::vector<std::pair<const Part*, std::pair<int, int>>> _libOuts;
      const MasterScore* _libOutsScore { nullptr };
      int _libOutsGeneration { -1 };
      bool _libOutsStale { true };
      std::map<int, int> _libSent;        // (port * 16 + channel) * 128 + cc -> value
      bool allowBackgroundRendering = false; // should be set to true only when playing, so no
                                             // score changes are possible.
      EventMap countInEvents;             // playlist of any metronome countin clicks
      // renderAgainPlaying: the playlist rendered again while playing, taken by the realtime thread
      // (swapEventsRT), then the old one, freed in the gui thread; _swapState 0 none, 1 waiting for the
      // realtime thread, 3 the realtime thread swapping (claimed from 1 by compare-exchange: the gui's timeout
      // takes back only an unclaimed 1), 2 taken
      EventMap _swapEvents;
      std::atomic<int> _swapState { 0 };
      void swapEventsRT();
      QQueue<NPlayEvent> _liveEventQueue; // playlist for score editing and note entry (rendered live)

      int playFrame;                      // current play position in samples, relative to the first frame of playback
      int countInPlayFrame;               // current play position in samples, relative to the first frame of countin
      int endUTick;                       // the final tick of midi events collected by collectEvents()

      EventMap::const_iterator playPos;   // moved in real time thread
      PlayStart _playStart;               // where playback was started (setPos): the pre-roll before it, realtime thread
      EventMap::const_iterator countInPlayPos;
      EventMap::const_iterator guiPos;    // moved in gui thread

      QList<const Note*> markedNotes;     // notes marked as sounding

      struct MetronomeCustomSample {
            std::vector<float> data;       // interleaved stereo

            unsigned frames() const
                  {
                  return unsigned(data.size() / 2);
                  }
            };

      std::atomic<const MetronomeCustomSample*> _customMetronomeTickSample { nullptr };
      std::atomic<const MetronomeCustomSample*> _customMetronomeTackSample { nullptr };

      // Samples are immutable after loading. Retired generations remain
      // alive while referenced by the realtime thread and are reclaimed
      // on a later sample reload
      std::vector<std::unique_ptr<MetronomeCustomSample>> _metronomeSampleStorage;

      std::atomic<const MetronomeCustomSample*> _tickCustomSampleInUse { nullptr };
      std::atomic<const MetronomeCustomSample*> _tackCustomSampleInUse { nullptr };
      std::atomic<const MetronomeCustomSample*> _independentTickCustomSampleInUse { nullptr };
      std::atomic<const MetronomeCustomSample*> _independentTackCustomSampleInUse { nullptr };

      QString _loadedMetronomeTickPath;
      QString _loadedMetronomeTackPath;
      int _loadedMetronomeSampleRate { 0 };

      uint tackRemain;        // metronome state (remaining audio samples)
      uint tickRemain;
      qreal tackVolume;       // relative volumes
      qreal tickVolume;
      qreal metronomeVolume;       // realtime-thread value
      qreal metronomeVolumeValue;  // GUI/persisted value

      uint independentTackRemain;
      uint independentTickRemain;
      qreal independentTackVolume;
      qreal independentTickVolume;

      unsigned initialMillisecondTimestampWithLatency; // millisecond timestamp (relative to PortAudio's initialization) of start of playback

      // MIDI sync out (libmscore/midisync.h, LIVE.md), realtime thread only: clock, SPP, start / stop
      // to the driver's sync port, timed within each period like the notes
      struct SyncOut {
            unsigned frame;               // in this period
            int status;
            int value;
            };
      static constexpr int MAX_SYNC_OUT = 512;
      MidiSync::Clock syncClock;
      bool syncStartPending { false };    // playing: start once the score (not the count-in) plays
      std::atomic<bool> _liveClips { false };   // Live plays the score (liveclips.h): no library events, no clock
      // a clip tab plays through its Live track (livemidiout.h): that score's events go there, not to the synthesizer
      std::atomic<int> _liveTrack { 0 };
      std::atomic<const MasterScore*> _liveTrackScore { nullptr };
      int _liveTrackSeen { 0 };                 // (realtime thread: the track the messages went to)
      LiveClipEdit::LiveMidi _liveMidi;         // (realtime thread)
      std::chrono::steady_clock::time_point _periodStart;   // (realtime thread: when this period's computing began)
      bool playOnLiveTrack(const NPlayEvent& event, unsigned framePos);
      SyncOut syncOut[MAX_SYNC_OUT];
      int syncOutCount { 0 };
      int syncOutDone { 0 };
      void syncFlush(unsigned framePos);

      QTimer* heartBeatTimer;
      QTimer* noteTimer;

      bool independentMetronomeEnabledValue;
      double independentMetronomeBpmValue;
      int independentMetronomeNumeratorValue;
      int independentMetronomeDenominatorValue;
      bool independentMetronomeFollowPlaybackValue;
      bool independentMetronomeBeatAccentsValue;

      // Realtime-thread copies of the configuration above
      bool independentMetronomeEnabledRT;
      double independentMetronomeBpmRT;
      int independentMetronomeNumeratorRT;
      int independentMetronomeDenominatorRT;
      bool independentMetronomeFollowPlaybackRT;
      bool independentMetronomeBeatAccentsRT;

      // True only while Follow Playback is controlling the
      // independent metronome
      bool independentMetronomeFollowPlaybackActiveRT;

      // Realtime-owned free-running clock state
      int independentMetronomeRtick;
      double independentMetronomeFramesUntilNextClick;

      /**
       * Preferences cached for faster access in realtime context.
       * Using QSettings-based Ms::Preferences directly results in
       * audible glitches on some systems (esp. MacOS, see #280493).
       */
      struct CachedPreferences {
            int portMidiOutputLatencyMilliseconds = 0;
            bool jackTimeBaseMaster = false;
            bool useJackTransport = false;
            bool useJackMidi = false;
            bool useJackAudio = false;
            bool useAlsaAudio = false;
            bool usePortAudio = false;
            bool usePulseAudio = false;

            void update();
            };
      CachedPreferences cachedPrefs;

      void startTransport();
      void stopTransport();

      // render ahead (Render ahead, above): the engine; the block the producer is rendering (producer thread);
      // whether this play may lead (nothing leaving MuseScore by MIDI, no JACK: decided at Play's start); a Stop
      // pressed (the stop's block drops what was rendered ahead); a seek's marks held until the jump is heard
      RenderAhead _ra;
      std::atomic<int> _raMode { 0 };                 // 0 direct (the callback renders), 1 render ahead, 2 closing (silence)
      std::atomic<int> _inCallback { 0 };             // audio callbacks inside process() now (exit: none in mode 1)
      RenderAhead::Block _raBlock;
      bool _raProducing { false };
      bool _raEligible { false };
      std::atomic<bool> _raUserStop { false };
      bool _continuousSeek { false };                 // (GUI) the next seek goes on from what plays: a loop's restart
      bool _guiPosPending { false };                  // (GUI) guiPos set by a seek not heard yet
      unsigned _guiPosJumps { 0 };
      void startRenderAhead();
      RenderAhead::Block produceAhead(unsigned frames, float* out);
      void toGuiRT(int msg, int arg = 0);
      int heardFrame() const;
      int producerTick() const;

      // late audio (Playback couldn't keep up, above): per play, counted in the callback, shown by the GUI thread
      struct LateAudio {
            std::atomic<unsigned> blocks { 0 };       // callbacks with late audio, one of:
            std::atomic<unsigned> overBudget { 0 };   // the callback took longer than its frames last
            std::atomic<unsigned> underruns { 0 };    // render ahead: the buffer ran out
            std::atomic<unsigned> deviceUnderflows { 0 }; // the device said so (PortAudio's output underflow)
            std::atomic<bool> warn { false };         // to show (once per play)
            bool warned { false };
            bool heard { false };                     // (callback) the last callback was heard playing
            std::chrono::steady_clock::time_point times[3];   // the last three late callbacks
            unsigned n { 0 };
            double budgetMs { 0 };
            };
      LateAudio _late;
      // the audio's health per play (guardOutput, in the callback; logged at the stop, logLateAudio): samples that
      // weren't numbers (NaN / inf: replaced by silence), samples at or over full scale, the largest block
      struct OutputHealth {
            std::atomic<unsigned> nonFinite { 0 };
            std::atomic<unsigned> fullScale { 0 };
            std::atomic<unsigned> maxFrames { 0 };
            std::atomic<float> peak { 0.f };
            };
      OutputHealth _health;
      void guardOutput(unsigned frames, float* buffer, bool heard);
      std::atomic<bool> _deviceUnderflow { false };
      AudioCapture* _capture { nullptr };             // MS_PLAY_CAPTURE (playcapture.h)
      double _stallAt { -1 };                         // MS_AUDIO_STALL "<s>:<ms>" (a test: processDirect sleeps once)
      int _stallMs { 0 };
      bool _stalled { false };
      void countLate(unsigned frames, std::chrono::steady_clock::time_point t0, bool underrun, bool heard);
      void processDirect(unsigned framesPerPeriod, float* buffer);

      void renderChunk(const MidiRenderer::Chunk&, EventMap*);
      void updateEventsEnd();

      void setPos(int);
      void playEvent(const NPlayEvent&, unsigned framePos);
      void guiToSeq(const SeqMsg& msg);
      void metronome(unsigned n, float* l, bool force);
      void independentMetronome(unsigned n, float* l);
      void mixIndependentMetronomeSamples(unsigned n, float* l);

      void mixMetronomeSample(unsigned n, float* p,
                              uint& remain, qreal volume,
                              const MetronomeCustomSample* customSample,
                              const double* defaultSample,
                              unsigned defaultFrames);

      void startMetronomeTick(qreal volume, bool independent);
      void startMetronomeTack(qreal volume, bool independent);
      qreal independentMetronomeEventVolume(const NPlayEvent& event) const;

      const MetronomeCustomSample* loadMetronomeSample(const QString& path);
      void reloadMetronomeSamples(bool force = false);

      const MetronomeCustomSample* acquireMetronomeSample(
            const std::atomic<const MetronomeCustomSample*>& published,
            std::atomic<const MetronomeCustomSample*>& inUse);

      void reclaimRetiredMetronomeSamples();

      void resetIndependentMetronomeRealtimeState();
      void syncIndependentMetronomeRealtimeConfig();
      void updateIndependentMetronomeFollowState();
      int independentMetronomeClickTicks() const;
      double independentMetronomeFramesPerClick() const;

      void seekCommon(int utick);
      void unmarkNotes();
      void updateSynthesizerState(int tick1, int tick2);
      void addCountInClicks();

      int getPlayStartUtick();

      inline QQueue<NPlayEvent>* liveEventQueue() { return &_liveEventQueue; }

   private slots:
      void seqMessage(int msg, int arg = 0);
      void heartBeatTimeout();
      void midiInputReady();
      void setPlaylistChanged() { playlistChanged = true; }
      void handleTimeSigTempoChanged();

   public slots:
      void setRelTempo(double);
      void seek(int utick);   // (render ahead: what was rendered ahead dropped, unless _continuousSeek)
      void seekRT(int utick);
      void stopNotes(int channel = -1, bool realTime = false);
      void start();
      void stop();
      void setPos(POS, unsigned);
      void setMetronomeGain(float val);

   signals:
      void started();
      void stopped();
      int toGui(int, int arg = 0);
      void heartBeat(int, int, int);
      void tempoChanged();
      void timeSigChanged();

   public:
      Seq();
      ~Seq();
      bool canStart();
      void rewindStart();
      void loopStart();
      void seekEnd();
      void nextMeasure();
      void nextChord();
      void prevMeasure();
      void prevChord();

      void collectEvents(int utick);
      void ensureBufferAsync(int utick);
      void guiStop();
      void stopWait();
      // a change playback hears without stopping (the owner, 2026-10-07): rendered again from the
      // playing position (renderAgainPlaying), or, where it may need other patches or another
      // synthesizer, stopped while it's made and started again where it was (stopForChange: the tick
      // to go on from or -1, then startAfterChange)
      void renderAgainPlaying();
      int stopForChange();
      void startAfterChange(int tick);
      void setLoopIn();
      void setLoopOut();
      void setLoopSelection();

      bool init(bool hotPlug = false);
      void exit();
      bool isRunning() const    { return running; }
      bool isPlaying() const    { return state == Transport::PLAY; }
      bool isStopped() const    { return state == Transport::STOP; }

      void processMessages();
      // the audio callback (every driver): processDirect here, or (render ahead) the finished audio copied
      void process(unsigned framesPerPeriod, float* buffer);
      void noteOutputUnderflow()   { _deviceUnderflow = true; }   // (the driver: the device ran out before this callback)
      bool renderingAhead() const  { return _raMode.load() == 1; }
      int renderAheadMs() const    { return renderingAhead() ? _ra.leadMs() : 0; }
      // (any thread) this play's late audio: callbacks with late audio, over budget, render-ahead underruns,
      // device underflows; the capture (MS_PLAY_CAPTURE), null without it
      unsigned lateBlocks() const        { return _late.blocks; }
      QString lateSummary() const;
      void logLateAudio();             // (GUI thread) at a stop: a line in "load times.log" when audio was late
      AudioCapture* capture() const      { return _capture; }
      bool heardPlaying() const;
      int getEndUTick() const   { return endUTick;  }
      bool isRealtime() const   { return true;     }
      void sendMessage(SeqMsg&) const;

      void setController(int, int, int);
      // the Mixer changed a library part's values (null: any part): hosted, its slots' gains and
      // pans (SoundLibraryHost::applyMixer); over MIDI out, the CCs on its routes
      void libraryMixerChanged(const Part* part = nullptr);
      // a sound library part's routes (port, channel): its hosted slots (slot = port * 16 + channel) or
      // its MIDI out routes; none for a part the library doesn't play
      std::vector<std::pair<int, int>> libraryOuts(const Part* part);
      // (GUI thread) wait for a chunk being rendered in the background, before the score's metaTags change
      // during playback (the renderer reads them); no other one starts before the GUI thread's next heartbeat
      void waitForRendering();
      virtual void sendEvent(const NPlayEvent&) override;
      void setScoreView(ScoreView*);
      MasterScore* score() const   { return cs; }
      // Live plays the score (mscore/liveclips.h): the library's routes get nothing from MuseScore and no
      // MIDI clock is sent (Live is the clock); MuseScore's own sounds still play
      void setLiveClips(bool on)   { _liveClips = on; }
      bool liveClips() const       { return _liveClips; }
      // a Live clip edited here (liveclipedit.h): score's events go to the Live track trackId (its MuseScore Link
      // copy), MuseScore's own synthesizer silent for them; (nullptr, 0): MuseScore's own sounds
      void setLiveTrack(const MasterScore* score, int trackId) { _liveTrackScore = score; _liveTrack = score ? trackId : 0; }
      int liveTrack() const        { return _liveTrack; }
      ScoreView* viewer() const { return cv; }
      void initInstruments(bool realTime = false);

      Driver* driver()                                 { return _driver; }
      void setDriver(Driver* d)                        { _driver = d;    }
      MasterSynthesizer* synti() const                 { return _synti;  }
      void setMasterSynthesizer(MasterSynthesizer* ms) { _synti = ms;    }

      int getCurTick();
      double curTempo() const;

      void putEvent(const NPlayEvent&, unsigned framePos = 0);
      void startNoteTimer(int duration);
      // (GUI thread) a clicked or entered note (a chord: all its notes) as playback plays it, for duration ms
      // (libmscore/notepreview.h): a part the sound library plays on its routes (hosted or MIDI out), an MS4 part
      // on the built-in synthesizer as MS4 renders it. False: the caller plays MuseScore 3.6's click (an MS3
      // part, playing, Live plays the score, a Live clip edited here, a note playback doesn't sound)
      bool playNotes(const std::vector<const Note*>& notes, int duration);
      virtual void startNote(int channel, int, int, double nt) override;
      virtual void startNote(int channel, int, int, int, double nt) override;
      virtual void playMetronomeBeat(BeatType type) override;

      void setIndependentMetronomeEnabled(bool enabled);
      bool independentMetronomeEnabled() const;

      void setIndependentMetronomeBpm(double bpm);
      double independentMetronomeBpm() const
            { return independentMetronomeBpmValue; }

      void setIndependentMetronomeTimeSignature(int numerator, int denominator);
      int independentMetronomeNumerator() const
            { return independentMetronomeNumeratorValue; }
      int independentMetronomeDenominator() const
            { return independentMetronomeDenominatorValue; }

      void setIndependentMetronomeFollowPlayback(bool follow);
      bool independentMetronomeFollowPlayback() const
            { return independentMetronomeFollowPlaybackValue; }

      void setIndependentMetronomeBeatAccents(bool enabled);
      bool independentMetronomeBeatAccents() const
            { return independentMetronomeBeatAccentsValue; }

      void eventToGui(NPlayEvent);
      void stopNoteTimer();
      void recomputeMaxMidiOutPort();
      float metronomeGain() const { return metronomeVolumeValue; }

      void setInitialMillisecondTimestampWithLatency();
      unsigned getCurrentMillisecondTimestampWithLatency(unsigned framePos) const;

      void preferencesChanged();
      };

extern Seq* seq;

//---------------------------------------------------------
//   GoOnPlaying
//    for a change that may need other patches or another synthesizer: playback stops for its scope
//    and starts again where it was (Seq::stopForChange, startAfterChange)
//---------------------------------------------------------

class GoOnPlaying {
      const int _tick;
   public:
      GoOnPlaying() : _tick(seq ? seq->stopForChange() : -1) {}
      ~GoOnPlaying() { if (seq) seq->startAfterChange(_tick); }
      GoOnPlaying(const GoOnPlaying&) = delete;
      GoOnPlaying& operator=(const GoOnPlaying&) = delete;
      };
extern void initSequencer();
extern bool initMidi();

} // namespace Ms
#endif

