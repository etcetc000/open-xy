"""Source paths for the versioned platform. Object and service names stay independent of paths."""
from .pipeline import ROOT

BASE = 'sdk/platform/opxy-1.2.1'
PLATFORM = ROOT / BASE
COMMON = ROOT / 'sdk/platform/common/extension'
DOMAINS = {
    'bar': ('BarInput.cpp', 'BarDisplay.cpp', 'BarStorage.cpp', 'bar_gate.s', 'BarService.hpp',
            'BarDenseView.hpp', 'BarEdit.hpp', 'bar_edit_read.inc', 'bar_edit_write.inc', 'BarNoteDisplay.hpp'),
    'audio': (
        'AmpEnvelope.hpp', 'AudioOwner.hpp', 'DspBlock.cpp', 'dsp_block_hooks.s', 'effect_slot.s', 'fx_object.cpp.in',
        'IdleCut.cpp', 'IdleCut.hpp', 'MasterBus.cpp', 'Mixer.cpp', 'mixer_hooks.s', 'SendBus.hpp',
        'SendFade.hpp', 'SendFx.cpp', 'Settles.hpp', 'voice.cpp.in', 'voice_clock.s', 'VoiceHeap.hpp',
        'voice_heap_arena.cpp.in', 'VoicePool.hpp', 'VoiceZero.hpp',
    ),
    'benchmark': (
        'Benchmark.cpp', 'Benchmark.hpp', 'benchmark_clock.s', 'benchmark_drum.cpp.in',
        'benchmark_effect.cpp.in', 'BenchmarkMix.hpp', 'benchmark_sample.cpp.in',
    ),
    'display': (
        'ExtendedDrawing.hpp', 'ExtendedRetained.hpp', 'GlyphAtlas.hpp', 'InstrumentOffer.hpp', 'PathGeometry.hpp',
        'RetainedDrawing.hpp', 'RgbaPalette.hpp', 'Screen.hpp', 'screen.svg', 'ScreenDrawing.hpp',
        'ScreenHeader.hpp', 'screen_hooks.s', 'ShapeFill.cpp', 'ShapeFill.hpp', 'shape_fill_hooks.s', 'screen_order.cpp.in', 'ScreenOrder.hpp', 'ScreenPlayer.hpp',
        'ScreenPlayerDrawing.hpp',
    ),
    'drum': (
        'DrumAmpEnvelope.cpp', 'DrumControlsStock.cpp', 'DrumDisplayStock.cpp', 'DrumFilter.hpp',
        'DrumHoldStrip.hpp', 'drum_hooks.s', 'DrumKitControls.cpp', 'DrumKitControls.hpp',
        'DrumKitVoice.hpp', 'DrumLockStore.hpp', 'DrumLocks.cpp', 'DrumLocks.hpp', 'DrumMachines.cpp',
        'DrumMachines.hpp', 'DrumModelEdit.hpp', 'drum_page.s', 'DrumSend.cpp', 'DrumSend.hpp',
        'drum_send_hooks.s', 'DrumStorage.hpp', 'DrumSynthesisStock.cpp', 'DrumTrackEnvelope.cpp',
        'DrumTrigger.cpp', 'DrumValues.hpp', 'DrumValuesStock.cpp', 'drum_voice.cpp.in', 'Drumline.cpp',
        'Drumline.hpp', 'drumline_hooks.s', 'DrumlinePage.hpp', 'KitScreen.hpp', 'LockHandles.cpp',
        'LockHandles.hpp', 'LockPool.hpp', 'pad_assignment.s', 'PadAssignmentStock.cpp',
    ),
    'extension': (
        'PerformanceRuntime.hpp', 'PerformanceCopies.inc', 'PerformanceGain.inc', 'PerformanceStock.inc',
        'PerformanceMic.inc', 'PerformancePanel.inc', 'PerformanceDisplay.inc', 'PerformanceTransport.inc',
        'MultiLfo.hpp', 'MultiLfoInternal.hpp', 'MultiLfoDots.cpp', 'MultiLfoLocks.hpp', 'MultiLfoRecall.cpp', 'MultiLfoFrame.cpp', 'MultiLfoPresets.cpp', 'MultiLfoAudio.cpp', 'MultiLfoAudio.hpp', 'MultiLfoAudioStock.cpp', 'MultiLfoControl.cpp', 'MultiLfoSend.cpp', 'MultiLfoState.cpp', 'multi_lfo_hooks.s', 'page_layer_hooks.s',
        'DevTools.cpp', 'ExtensionStock.cpp', 'InputMonitor.hpp', 'InputMonitorAbsent.cpp', 'InputMonitorAudio.cpp',
        'input_monitor_hooks.s', 'InputMonitorPopup.hpp', 'InputMonitorStock.cpp', 'InputMonitorUi.cpp',
        'live_input_hooks.s', 'LiveInputMenu.cpp', 'LiveInputStock.cpp', 'LiveInputTransport.hpp',
        'MasterFilter.hpp', 'master_filter_hooks.s', 'MasterFilterPanel.cpp', 'MasterFilterState.cpp',
        'MasterFilterStock.cpp', 'MasterProcessor.hpp', 'MasterProcessorPanel.hpp',
        'SampleStudioAudio.cpp', 'sample_studio_hooks.s', 'SampleStudioHost.cpp', 'UsbHost.cpp',
    ),
    'loadable': (
        'loadable.cpp.in', 'loaded_voice.cpp.in', 'LoadActivate.hpp', 'LoadBytes.hpp', 'LoadCatalog.hpp',
        'LoadContent.hpp', 'LoadContract.hpp', 'LoadCrash.hpp', 'LoadDescriptor.hpp', 'LoadedVoices.hpp',
        'LoadEntries.hpp', 'LoadExtensions.hpp', 'LoadFile.hpp', 'LoadFollow.hpp', 'LoadGui.hpp', 'LoadHeap.hpp',
        'LoadJson.hpp', 'LoadLeaving.hpp', 'LoadLog.hpp', 'LoadManifest.hpp', 'LoadMessages.hpp', 'LoadOnChip.hpp',
        'LoadOverlay.hpp', 'LoadPackage.hpp', 'LoadPages.hpp', 'LoadPart.hpp', 'LoadPlan.hpp', 'LoadRooms.hpp', 'LoadRows.hpp',
        'LoadSites.hpp', 'LoadSlots.hpp', 'LoadStandIns.hpp', 'LoadStatus.hpp', 'LoadStock.hpp', 'LoadValues.hpp', 'LoadWanted.hpp',
    ),
    'player/lifecycle': (
        'PlayerLifecycle.cpp', 'player_lifecycle_hooks.s', 'PlayerLoops.cpp', 'PlayerProject.cpp',
        'PlayerGlobal.cpp',
    ),
    'player': (
        'NoteActivity.cpp', 'NoteActivity.hpp', 'NoteContainer.hpp', 'PlayerActivity.hpp',
        'PlayerButtons.cpp', 'PlayerControls.hpp', 'player_drawing.cpp.in',
        'PlayerHandoffs.hpp', 'player_hooks.s',
        'PlayerLifetimes.hpp', 'player_object.cpp.in', 'player_page.cpp.in',
        'PlayerMachines.cpp', 'PlayerPlans.hpp', 'PlayerUiClock.hpp', 'player_source_hooks.s', 'Players.cpp', 'Players.hpp',
        'TonePitch.cpp', 'TonePitch.hpp', 'tone_pitch_hooks.s', 'ToneVoices.cpp', 'tone_voices_hooks.s',
        'TrackInstrument.cpp', 'track_instrument_hooks.s',
    ),
    'project': (
        'PerformanceRecords.inc', 'PerformanceRead.inc',
        'Checkpoint.cpp', 'Checkpoint.hpp', 'CheckpointControl.cpp', 'CheckpointControl.hpp',
        'FileDelete.hpp', 'folder_hooks.s', 'Presets.cpp', 'ProjectCompanion.cpp', 'ProjectCompanion.hpp',
        'ProjectFiles.hpp',
    ),
    'runtime': (
        'AudioRelief.cpp', 'AudioRelief.hpp', 'Barrier.hpp', 'CodeCache.hpp', 'DeviceIdentity.cpp',
        'device_identity_hooks.s', 'floor_hooks.s', 'hook.inc', 'hook.s',
        'L2Data.hpp', 'L2Loader.cpp', 'L2Loader.hpp', 'l2_loader_hooks.s', 'LateBlocks.cpp',
        'LateBlocks.hpp', 'MachineRecord.hpp', 'MachineTables.cpp', 'ModPages.hpp', 'OutputSlack.cpp', 'OutputSlack.hpp',
        'output_slack_hooks.s', 'profiling.s', 'Registration.cpp', 'Registration.hpp',
        'registration_stock.cpp.in', 'shared_pool_hooks.s', 'SharedPool.cpp', 'SharedPool.hpp',
        'startup.cpp.in', 'startup_exit.s', 'startup_label.s.in', 'Stock.hpp', 'StockSymbol.hpp',
        'voice_recount.s',
    ),
    'sample': (
        'SampleCache.cpp', 'SampleCache.hpp', 'sample_cache_hooks.s', 'SampleCacheStock.cpp',
        'SampleCallbacks.cpp', 'sample_hooks.s', 'SampleMachines.cpp', 'SampleMachines.hpp',
        'SampleOverview.cpp', 'SampleOverview.hpp', 'SampleOverviewStock.cpp', 'SamplePreview.hpp',
        'SampleProgress.cpp', 'SampleProgressStock.cpp', 'SampleSliceClock.cpp', 'SampleSliceClock.hpp',
        'SampleSliceEntry.cpp', 'sample_voice.cpp.in', 'sample_voice_refusal.cpp.in', 'StockBrowser.cpp',
        'StockBrowser.hpp', 'StockSample.hpp',
    ),
    'synth': (
        'KeyboardOctaves.cpp', 'KeyboardOctaves.hpp', 'Lfo.cpp', 'Lfo.hpp', 'lfo_hooks.s', 'LfoStock.cpp',
        'ShiftRow.hpp', 'SynthControls.cpp', 'SynthControls.hpp', 'SynthPages.cpp', 'SynthShift.hpp',
        'synth_shift_hooks.s', 'TrackStage.cpp', 'TrackStage.hpp', 'track_stage_voice.cpp.in',
    ),
    'telemetry': (
        'AudioTelemetry.hpp', 'AudioTransportNative.hpp', 'control_interaction_native.inc',
        'EncoderActivity.hpp', 'OutputLevels.hpp', 'telemetry_hooks.s', 'TelemetryNative.cpp',
        'TelemetryRegistry.cpp',
    ),
    'tape': ('TapeHost.cpp', 'TapeHost.hpp'),
    'track': (
        'AuxBrain.cpp', 'AuxBrain.hpp', 'aux_brain_hooks.s', 'aux_hooks.s', 'AuxMenu.cpp', 'aux_menu_hooks.s',
        'AuxTracks.cpp', 'track_call.s', 'TrackControl.cpp', 'TrackControl.hpp', 'track_control_hooks.s',
        'TrackControlProject.cpp', 'track_hooks.s',
    ),
}
PATHS = {name: domain + '/' + name for domain, names in DOMAINS.items() for name in names}
INCLUDES = (PLATFORM, *(PLATFORM / d for d in DOMAINS), COMMON)
FLAGS = tuple('-I' + str(folder) for folder in INCLUDES)


def cpp_stem(identifier):
    """Map a stable snake_case unit or table symbol to its C++ filename stem."""
    return ''.join(part[:1].upper() + part[1:] for part in identifier.split('_'))


def relative(name):
    """A source basename or an already domain-qualified path."""
    if '/' not in name and name.endswith(('.cpp', '.hpp')) and name not in PATHS:
        stem, suffix = name.rsplit('.', 1)
        return PATHS.get(cpp_stem(stem) + '.' + suffix, name)
    return PATHS.get(name, name)
