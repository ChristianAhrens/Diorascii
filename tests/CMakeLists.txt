add_executable(diorascii_tests test_main.cpp)
find_package(Threads REQUIRED)
target_link_libraries(diorascii_tests PRIVATE diorascii_app diorascii_core diorascii_term Threads::Threads)
diorascii_warnings(diorascii_tests)
add_test(NAME diorascii_tests COMMAND diorascii_tests)

# The binary reports a version that CMake took from the changelog (or the release tag).
add_test(NAME diorascii_reports_version COMMAND diorascii --version)
string(REGEX REPLACE "([.+])" "\\\\\\1" DIORASCII_VERSION_REGEX "${DIORASCII_VERSION_STRING}")
set_tests_properties(diorascii_reports_version PROPERTIES
  PASS_REGULAR_EXPRESSION "^diorascii ${DIORASCII_VERSION_REGEX}")

# The speaker layout option: a known layout is accepted, anything else is an error.
add_test(NAME diorascii_accepts_an_audio_layout COMMAND diorascii --audio-layout 7.1.4 --dump 1 --scene forest)
add_test(NAME diorascii_accepts_audio_layout_auto COMMAND diorascii --audio-layout auto --dump 1 --scene forest)
add_test(NAME diorascii_rejects_an_unknown_audio_layout COMMAND diorascii --audio-layout 7.1.3 --dump 1 --scene forest)
set_tests_properties(diorascii_rejects_an_unknown_audio_layout PROPERTIES WILL_FAIL TRUE)
add_test(NAME diorascii_rejects_an_audio_layout_without_a_value COMMAND diorascii --audio-layout)
set_tests_properties(diorascii_rejects_an_audio_layout_without_a_value PROPERTIES WILL_FAIL TRUE)

# The dump size option: WxH is accepted, a malformed size is an error.
add_test(NAME diorascii_accepts_a_dump_size COMMAND diorascii --size 60x15 --dump 1 --scene forest)
add_test(NAME diorascii_rejects_a_malformed_dump_size COMMAND diorascii --size 60x --dump 1 --scene forest)
set_tests_properties(diorascii_rejects_a_malformed_dump_size PROPERTIES WILL_FAIL TRUE)

# Sound-design options: the list, and requests that are refused before any sound device is opened.
add_test(NAME diorascii_lists_the_sounds COMMAND diorascii --list-sounds)
set_tests_properties(diorascii_lists_the_sounds PROPERTIES PASS_REGULAR_EXPRESSION "mountains\\.eagle +object +eagle cry")
add_test(NAME diorascii_rejects_an_unknown_sound COMMAND diorascii --sound forest.kazoo)
set_tests_properties(diorascii_rejects_an_unknown_sound PROPERTIES PASS_REGULAR_EXPRESSION "unknown sound 'forest\\.kazoo'")
add_test(NAME diorascii_rejects_sounds_of_two_scenes COMMAND diorascii --sound mountains.eagle,aquarium.whale)
set_tests_properties(diorascii_rejects_sounds_of_two_scenes PROPERTIES PASS_REGULAR_EXPRESSION "different scenes")
add_test(NAME diorascii_rejects_a_sound_option_without_a_sound COMMAND diorascii --night)
set_tests_properties(diorascii_rejects_a_sound_option_without_a_sound PROPERTIES PASS_REGULAR_EXPRESSION "--night works only with --sound")
foreach(bad "--level;loud" "--at;1" "--at;0,0,0" "--seconds;0")
  string(MAKE_C_IDENTIFIER "${bad}" bad_name)
  add_test(NAME diorascii_rejects${bad_name} COMMAND diorascii --sound city.siren ${bad})
  set_tests_properties(diorascii_rejects${bad_name} PROPERTIES PASS_REGULAR_EXPRESSION "usage: diorascii")
endforeach()

# Not a test: CPU cost of the ambient synth per scene and layout (run by scripts/bench-audio.sh).
add_executable(diorascii_bench_audio bench_audio.cpp)
target_link_libraries(diorascii_bench_audio PRIVATE diorascii_core)
diorascii_warnings(diorascii_bench_audio)
