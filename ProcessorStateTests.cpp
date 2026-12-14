#include <catch2/catch_test_macros.hpp>
#include "PluginProcessor.h"

TEST_CASE("Processor State Recall Preserves Custom M01/M03 Splines Across Sessions", "[State]")
{
    MergeAudioProcessor procA;
    std::vector<SplineNode> customM03 = { { 0.0f, 1.0f, 0.5f }, { 0.5f, 0.2f, -0.5f }, { 1.0f, 0.0f, 0.0f } };
    procA.setM03SplineNodes(customM03);

    juce::MemoryBlock state;
    procA.getStateInformation(state);

    MergeAudioProcessor procB;
    procB.setStateInformation(state.getData(), static_cast<int>(state.getSize()));

    REQUIRE(procB.getM03SplineNodes().size() == 3);
    REQUIRE(procB.getM03SplineNodes()[1].x == 0.5f);
    REQUIRE(procB.getM03SplineNodes()[1].y == 0.2f);
}
