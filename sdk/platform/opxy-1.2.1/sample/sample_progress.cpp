/// @file

// GUI-thread status consumer. The cache integration supplies a coherent
// same-role snapshot; this file does not read worker/audio shared storage.
/// @brief GUI-thread status consumer.
/// @return Context used to associate the popup with its active sample.
extern "C" int sdk_sample_progress_context() __asm__("sdk_sample_progress_context");
/// @brief Check whether the current notification belongs to sample preparation.
/// @return Whether the progress popup is currently visible.
extern "C" int sdk_sample_popup_active() __asm__("sdk_sample_popup_active");
/// @brief Check whether the current notification belongs to sample preparation.
/// @param text Character input for this operation.
/// @param length Extent of the current range.
/// @return Whether the popup belongs to the supplied sample operation.
extern "C" int sdk_sample_popup_matches(const char*, unsigned) __asm__("sdk_sample_popup_matches");
/// @brief Display a short sample status message for the requested duration.
/// @param text Character input for this operation.
/// @param seconds_bits Bit representation of the duration in seconds.
extern "C" void sdk_sample_popup_publish(const char*, unsigned) __asm__("sdk_sample_popup_publish");
extern "C" void sdk_sample_progress_update(unsigned, unsigned, unsigned)
    __asm__("sdk_sample_progress_update");

namespace {
/// Value observed on the last update.
char previous[32];
/// Last observed length for change detection.
unsigned previous_length;
/// Generation of the most recent failed preparation.
unsigned failed_generation;
/// Tracks whether have previous applies during sample audition and loading feedback.
bool have_previous;
/// Tracks whether failure shown applies during sample audition and loading feedback.
bool failure_shown;

/// @brief Publish the current record for sample audition and loading feedback.
/// @param text Character input for this operation.
/// @param length Extent of the current range.
/// @param duration Length of the transition in processing steps.
void publish(const char* text, unsigned length, unsigned duration) {
    sdk_sample_popup_publish(text, duration);
    for (unsigned i = 0; i <= length; ++i) previous[i] = text[i];
    previous_length = length;
    have_previous = true;
}
}

// state: 0 idle, 1 preparing, 2 ready, 3 failed, 4 cache full. Generations identify jobs,
// including retries. Only the cache GUI tick calls this function.
/// @brief State: 0 idle, 1 preparing, 2 ready, 3 failed, 4 cache full.
/// @param state Bookkeeping preserved between calls.
/// @param percent Whole percentage from zero to one hundred.
/// @param generation Changes when the source is replaced so stale work can be discarded.
extern "C" void sdk_sample_progress_update(unsigned state, unsigned percent,
                                            unsigned generation) {
    if (state != 1 && state != 3 && state != 4) return;
    if (!sdk_sample_progress_context()) return;
    if (state >= 3 && failure_shown && generation == failed_generation) return;
    if (sdk_sample_popup_active() &&
        (!have_previous || !sdk_sample_popup_matches(previous, previous_length)))
        return;
    if (state >= 3) {
        if (state == 4) publish("Sample cache full", 17, 0x40400000u);
        else publish("Sample failed", 13, 0x40400000u); // Three seconds, then expires.
        failed_generation = generation;
        failure_shown = true;
        return;
    }
    char message[32];
    const char* prefix = "Preparing sample ";
    unsigned count = 0;
    while (prefix[count]) { message[count] = prefix[count]; ++count; }
    if (percent > 100) percent = 100;
    if (percent == 100) {
        message[count++] = '1';
        message[count++] = '0';
        message[count++] = '0';
    } else {
        unsigned tens = 0;
        while (percent >= 10) { percent -= 10; ++tens; }
        if (tens) message[count++] = static_cast<char>('0' + tens);
        message[count++] = static_cast<char>('0' + percent);
    }
    message[count++] = '%';
    message[count] = 0;
    // A short, nonpersistent notification expires even if the job vanishes.
    // A later system notification wins and is never cleared by this component.
    publish(message, count, 0x3f000000u); // Half a second.
}
