/* Sortie MIDI vers le synthé General MIDI du Mac (AudioToolbox, unité DLSSynth) */
#ifdef __APPLE__
#include <AudioToolbox/AudioToolbox.h>
#include <AudioUnit/AudioUnit.h>
#include <stdlib.h>
#include <stdint.h>

typedef struct { AUGraph graph; AudioUnit synth; } MacMidi;

void mac_midi_send(void *ctx, uint8_t st, uint8_t d1, uint8_t d2)
{
    MacMidi *m = ctx;
    if (m && m->synth) MusicDeviceMIDIEvent(m->synth, st, d1, d2, 0);
}

void *mac_midi_open(void)
{
    MacMidi *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    AudioComponentDescription sd = { kAudioUnitType_MusicDevice, kAudioUnitSubType_DLSSynth, kAudioUnitManufacturer_Apple, 0, 0 };
    AudioComponentDescription od = { kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput, kAudioUnitManufacturer_Apple, 0, 0 };
    AUNode sn, on;
    if (NewAUGraph(&m->graph) != noErr) goto fail;
    if (AUGraphAddNode(m->graph, &sd, &sn) != noErr || AUGraphAddNode(m->graph, &od, &on) != noErr) goto fail;
    if (AUGraphOpen(m->graph) != noErr) goto fail;
    if (AUGraphConnectNodeInput(m->graph, sn, 0, on, 0) != noErr) goto fail;
    if (AUGraphNodeInfo(m->graph, sn, NULL, &m->synth) != noErr) goto fail;
    if (AUGraphInitialize(m->graph) != noErr || AUGraphStart(m->graph) != noErr) goto fail;
    return m;
fail:
    if (m->graph) DisposeAUGraph(m->graph);
    free(m);
    return NULL;
}

void mac_midi_close(void *ctx)
{
    MacMidi *m = ctx;
    if (!m) return;
    AUGraphStop(m->graph); DisposeAUGraph(m->graph);
    free(m);
}
#endif
