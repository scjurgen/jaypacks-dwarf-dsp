# Explore programs behind the charts in documentation/ (JP_BUILD_DOCS). Each writes plain
# text for documentation/Plot/PyConPlot.py; dev-scripts/dev-docs-plots.sh builds, runs and
# renders them.

function(jp_docs_explore target source)
    add_executable(${target} ${source})
    target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR})
    target_compile_options(${target} PRIVATE -O2)
    add_dependencies(docs_explore ${target})
endfunction()

add_custom_target(docs_explore)

jp_docs_explore(OrnsteinUhlenbeckExplore OrnsteinUhlenbeck/OrnsteinUhlenbeckExplore.cpp)
jp_docs_explore(PoleMixingExplore Filters/PoleMixing/PoleMixingExplore.cpp)
jp_docs_explore(ChebyshevExplore Filters/Chebyshev/ChebyshevExplore.cpp)
jp_docs_explore(PinkFilterExplore Filters/PinkFilter/PinkFilterExplore.cpp)
jp_docs_explore(HalfbandExplore Filters/Halfband/HalfbandExplore.cpp)
jp_docs_explore(DissanovaExplore Dissanova/DissanovaExplore.cpp)
jp_docs_explore(ShipAhoyExplore ShipAhoy/ShipAhoyExplore.cpp)
jp_docs_explore(AnalysisExplore Analysis/AnalysisExplore.cpp)
jp_docs_explore(YinPitchExplore YinPitch/YinPitchExplore.cpp)
jp_docs_explore(EigenghostExplore Eigenghost/EigenghostExplore.cpp)
jp_docs_explore(JaysTwinExplore JaysTwin/JaysTwinExplore.cpp)
jp_docs_explore(TwinSplitExplore JaysTwin/TwinSplitExplore.cpp)
jp_docs_explore(JaysBmanExplore JaysBman/JaysBmanExplore.cpp)
jp_docs_explore(SilenceGateExplore SilenceGate/SilenceGateExplore.cpp)
jp_docs_explore(CompressorExplore Compressor/CompressorExplore.cpp)
jp_docs_explore(WavetablesExplore Wavetables/WavetablesExplore.cpp)
jp_docs_explore(ChronochromaExplore Chronochroma/ChronochromaExplore.cpp)
jp_docs_explore(PhaseVocoderExplore PhaseVocoder/PhaseVocoderExplore.cpp)
target_link_libraries(PhaseVocoderExplore PRIVATE jp_pffft)
jp_docs_explore(PeakPitchExplore PeakPitch/PeakPitchExplore.cpp)
target_link_libraries(PeakPitchExplore PRIVATE jp_pffft)
