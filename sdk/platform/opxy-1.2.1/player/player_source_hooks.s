/* A note player's note source (SDK 1.46, resources.noteSource): the player_source service,
 * linked only with a player declaring it (tooling/native.py). Every other build links
 * neither this unit nor its hook, and compiles Players.cpp and every player's own unit as
 * it is without them.
 *
 * Stock's note start (8d595738) hands a note to the track's player through one call,
 * CALL 8d57ede0 at 8d595b6e (the track's player's note-on, +0x14), made only for a note
 * whose flags carry bit 1. That call enters here instead, in note start's frame: FP is note
 * start's, its source argument (its eighth, 0 for a note of the track's pattern, 1 for a
 * key) at [FP + 0x24] and its event argument (its twelfth: a MIDI-in note-on's event, null
 * for a key of the OP-XY's own keyboard) at [FP + 0x34]; stock never writes either slot.
 * The stub writes where the note came from (opxy::player::NoteSource) for the declaring
 * player's press to read (Players.hpp), then continues into 8d57ede0 with every argument
 * as stock passed it and RETS stock's: R0-R2 and [SP + 12] untouched. It uses only P0, P1,
 * R3 and CC, which the call it replaces may clobber as well.
 */
.section .text
.align 2

.global sdk_player_source_call
.type sdk_player_source_call, STT_FUNC
sdk_player_source_call:
    P0 = [FP + 0x24];       /* note start's source argument */
    P1 = [FP + 0x34];       /* its event argument */
    R3 = 0;                 /* SequencedNote: source 0 */
    CC = P0 == 0;
    IF CC JUMP .Lsource_store;
    R3 = 3;                 /* OtherNote: any other source */
    CC = P0 == 1;
    IF !CC JUMP .Lsource_store;
    R3 = 1;                 /* KeyboardNote: source 1 without an event */
    CC = P1 == 0;
    IF CC JUMP .Lsource_store;
    R3 = 2;                 /* MidiNote: source 1 with MIDI in's event */
.Lsource_store:
    P0.H = sdk_player_note_source;
    P0.L = sdk_player_note_source;
    B [P0] = R3;
    P0.H = stock_8d57ede0;
    P0.L = stock_8d57ede0;
    JUMP (P0);
.size sdk_player_source_call, .-sdk_player_source_call

.section .bss
.align 4
.global sdk_player_note_source
.type sdk_player_note_source, STT_OBJECT
sdk_player_note_source:
    .zero 4
.size sdk_player_note_source, 4
