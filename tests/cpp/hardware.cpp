#include <opxy/hardware/Key.hpp>
#include <opxy/hardware/StockEngine.hpp>
#include <opxy/hardware/Track.hpp>
#include <opxy/hardware/TrackParameter.hpp>
#include <opxy/hardware/audio_format.hpp>
#include <opxy/music/Division.hpp>
#include <opxy/time/Tempo.hpp>
#include <opxy/time/Ticks96.hpp>
#include <opxy/time/clock.hpp>

#include "require.hpp"

using namespace opxy;
using namespace opxy::hardware;

static_assert(!InstrumentTrack::fromNumber(0) && !InstrumentTrack::fromNumber(9));
static_assert(!Track::fromFirmwareIndex(16) && !Track::fromFirmwareIndex(256));
static_assert(!TrackWord::fromIndex(58) && !TrackWord::fromIndex(0xffffffffu));
static_assert(Track{InstrumentTrack{InstrumentTrack::Id::Track5}}.firmwareIndex() == 4);
static_assert(Track{AuxTrack{AuxTrack::Id::ExternalCv}}.firmwareIndex() == 11);
static_assert(static_cast<u32>(Module::M1) == 1 && static_cast<u32>(Key::M1) == 6);
static_assert(static_cast<u32>(Encoder::White) == 3 && static_cast<u32>(Key::Record) == 50);
static_assert(static_cast<u32>(StockEngine::DrumSampler) == 3);
static_assert(static_cast<u32>(StockPage::DrumSampler) == 7);
static_assert(TrackWord{TrackParameter::FilterCutoff}.index() == 16);
static_assert(info(TrackParameter::FxISend).confidence == Confidence::Verified);
static_assert(info(TrackWord::fromIndex(57).value()).reservedBySdk);
static_assert(block_frames == 64 && kSampleRate == 44100 && kBlockRateMilliHz == 689063);
static_assert(!time::Tempo{}.available() && time::Tempo{1205}.tenthsBpm() == 1205);
static_assert(time::Tempo{1205}.wholeBpm() == 120 && time::Ticks96{193}.withinQuarter() == 1);
static_assert(time::Ticks96{1}.since(time::Ticks96{0xffffffffu}) == 2);
static_assert(time::kPlayerStepsPerQuarter == player::steps_per_quarter);
static_assert(time::kStockTicksPerQuarter == 8 * time::kPlayerStepsPerQuarter);

int main()
{
    OPXY_REQUIRE(music::sixteenths(music::Division::DottedEighth) == 12);
    for (u32 i = 0; i < 16; ++i) {
        const auto track = Track::fromFirmwareIndex(i).value();
        OPXY_REQUIRE(track.firmwareIndex() == i);
        OPXY_REQUIRE(track.isInstrument() == (i < 8));
        OPXY_REQUIRE(track.isAux() == (i >= 8));
        if (i < 8) {
            const auto instrument = track.asInstrument().value();
            OPXY_REQUIRE(!track.asAux() && instrument.number() == i + 1);
            OPXY_REQUIRE(Track{instrument}.firmwareIndex() == i);
        } else {
            OPXY_REQUIRE(!track.asInstrument() &&
                         Track{track.asAux().value()}.firmwareIndex() == i);
        }
    }
    for (u32 i = 0; i < 58; ++i) {
        const auto word = TrackWord::fromIndex(i).value();
        const auto facts = info(word);
        OPXY_REQUIRE(word.index() == i && facts.provenance[0]);
        OPXY_REQUIRE(facts.hasLockSlot == (i < 42));
        OPXY_REQUIRE(facts.reservedBySdk == ((i >= 36 && i <= 38) || i == 57));
        const bool known =
            i <= 12 || (i >= 15 && i <= 19) || i == 22 || i == 23 || (i >= 32 && i <= 35);
        OPXY_REQUIRE((facts.confidence == Confidence::Verified) == known);
    }
    const u32 lengths[] = {2, 3, 4, 6, 8, 12, 16, 32};
    for (u32 i = 0; i < 8; ++i) {
        const auto divisionId = music::fromControl(static_cast<i32>(i << 28));
        OPXY_REQUIRE(static_cast<u32>(divisionId) == i);
        OPXY_REQUIRE(music::sixteenths(divisionId) == lengths[i]);
    }
    return 0;
}
