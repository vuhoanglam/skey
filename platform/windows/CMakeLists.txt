enable_language(CXX RC)
add_executable(skey_path WIN32 install_path.cpp)
target_compile_features(skey_path PRIVATE cxx_std_17)
target_compile_definitions(skey_path PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
target_link_libraries(skey_path PRIVATE advapi32 shell32)
if(MSVC)
  target_compile_options(skey_path PRIVATE /W4 /permissive- /Os)
  target_link_options(skey_path PRIVATE /ENTRY:checkLocation)
elseif(MINGW)
  target_link_options(skey_path PRIVATE -Wl,--entry,checkLocation -nostartfiles -static)
endif()
option(SKEY_TSF_VNI "Use VNI as the initial Windows input method" OFF)
add_library(skey_tsf MODULE tsf.cpp registration.cpp skey.def tsf.rc)
target_include_directories(skey_tsf PRIVATE ../shared)
target_compile_features(skey_tsf PRIVATE cxx_std_17)
target_compile_definitions(skey_tsf PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00
  $<$<BOOL:${SKEY_TSF_VNI}>:SKEY_TSF_VNI>)
target_link_libraries(skey_tsf PRIVATE skey ole32 oleaut32 uuid user32 advapi32)
set_target_properties(skey_tsf PROPERTIES PREFIX "")
if(MSVC)
  target_compile_options(skey_tsf PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive->")
elseif(MINGW)
  target_compile_options(skey_tsf PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
  target_link_options(skey_tsf PRIVATE -static)
endif()

if(BUILD_TESTING)
  function(windows_cases target sources)
    add_executable(${target} ${sources})
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_compile_definitions(${target} PRIVATE
      UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(${target} PRIVATE skey ole32 oleaut32 user32 advapi32 uuid)
    if(MSVC)
      target_compile_options(${target} PRIVATE /utf-8 /W4 /permissive-)
    elseif(MINGW)
      target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
      target_link_options(${target} PRIVATE -static)
    endif()
    foreach(case IN LISTS ARGN)
      add_test(NAME windows_${target}_${case} COMMAND ${target} ${case})
    endforeach()
  endfunction()
  windows_cases(tsf_mock "tsf_test.cpp;tsf.cpp"
    composition terminated transitory selection caret suggestion sandbox denied reentrant escape fields backend resume macros third_o settings)
  windows_cases(hook_engine "hook_test.cpp;hook.cpp"
    injected unicode altgr isolation focus click pending navigation chords toggle profiles rules restore third_o restore_chord autocomplete ime reopen suggestions address_bar barriers)
  target_link_libraries(hook_engine PRIVATE imm32)
  windows_cases(updates "updates_test.cpp" release child urls checksum cng)
  target_link_libraries(updates PRIVATE runtimeobject winhttp bcrypt shell32)
  add_executable(skey_tsf_keys key_test.cpp)
  target_compile_features(skey_tsf_keys PRIVATE cxx_std_17)
  target_link_libraries(skey_tsf_keys PRIVATE skey)
  target_compile_definitions(skey_tsf_keys PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
  if(MSVC)
    target_compile_options(skey_tsf_keys PRIVATE /utf-8)
  endif()
  add_executable(skey_tsf_smoke smoke.cpp)
  target_compile_features(skey_tsf_smoke PRIVATE cxx_std_17)
  target_compile_definitions(skey_tsf_smoke PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
  target_link_libraries(skey_tsf_smoke PRIVATE skey user32 uuid)
  if(MINGW)
    target_link_options(skey_tsf_keys PRIVATE -static)
    target_link_options(skey_tsf_smoke PRIVATE -municode -static)
  endif()
  add_dependencies(skey_tsf_smoke skey_tsf)
  add_test(NAME windows_tsf_abi COMMAND skey_tsf_smoke $<TARGET_FILE:skey_tsf>)
  add_test(NAME windows_tsf_keys COMMAND skey_tsf_keys)
endif()

# windres does not report ICON files as preprocessor dependencies.
set(shared "${CMAKE_CURRENT_SOURCE_DIR}/../shared")
set_property(SOURCE tsf.rc companion.rc APPEND PROPERTY OBJECT_DEPENDS "${shared}/SKey.ico")
set_property(SOURCE companion.rc APPEND PROPERTY OBJECT_DEPENDS
  "${shared}/tray-v.ico" "${shared}/tray-e.ico" "${shared}/tray-off.ico")
add_executable(skey_app WIN32 companion.cpp hook.cpp companion.rc)
target_compile_features(skey_app PRIVATE cxx_std_17)
target_compile_definitions(skey_app PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00
  $<$<BOOL:${SKEY_TSF_VNI}>:SKEY_TSF_VNI>)
target_include_directories(skey_app PRIVATE ../shared)
target_link_libraries(skey_app PRIVATE skey gdiplus gdi32 user32 imm32 ole32
  shell32 comctl32 comdlg32 dwmapi advapi32 winhttp uuid runtimeobject bcrypt wtsapi32)
set_target_properties(skey_app PROPERTIES OUTPUT_NAME SKey)
if(MSVC)
  target_sources(skey_app PRIVATE companion.manifest)
  target_link_libraries(skey_app PRIVATE delayimp.lib)
  target_link_options(skey_app PRIVATE
    /DELAYLOAD:gdiplus.dll /DELAYLOAD:winhttp.dll /DELAYLOAD:comdlg32.dll /DELAYLOAD:ole32.dll
    /DELAYLOAD:dwmapi.dll /DELAYLOAD:bcrypt.dll /DELAYLOAD:wtsapi32.dll)
  target_compile_options(skey_app PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive->" "$<$<COMPILE_LANGUAGE:RC>:/c65001>")
  # The panel is cold code. The hook keeps the speed-first defaults.
  set_property(SOURCE companion.cpp APPEND PROPERTY COMPILE_OPTIONS /Os)
elseif(MINGW)
  target_compile_options(skey_app PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
  # Cross-toolchains can expose only *-gcc-posix. Use the selected target
  # preprocessor for Windows dialog resources instead of the build machine's.
  if(CMAKE_CROSSCOMPILING AND CMAKE_RC_COMPILER MATCHES "windres")
    set_property(SOURCE tsf.rc companion.rc APPEND PROPERTY COMPILE_OPTIONS
      "--preprocessor=${CMAKE_C_COMPILER}" --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED)
  endif()
  target_link_options(skey_app PRIVATE -municode -static)
endif()
if(BUILD_TESTING)
  add_test(NAME windows_install_path COMMAND powershell.exe -NoProfile -NonInteractive
    -ExecutionPolicy RemoteSigned -File "${CMAKE_CURRENT_SOURCE_DIR}/install_path_test.ps1"
    "$<TARGET_FILE:skey_path>")
  add_test(NAME windows_binary_versions COMMAND powershell.exe -NoProfile -NonInteractive
    -ExecutionPolicy RemoteSigned -File "${CMAKE_CURRENT_SOURCE_DIR}/version_test.ps1"
    "${PROJECT_VERSION}" "$<TARGET_FILE:skey_app>" "$<TARGET_FILE:skey_tsf>")
  add_test(NAME windows_app_smoke COMMAND skey_app --self-test)
  set_tests_properties(windows_app_smoke PROPERTIES TIMEOUT 30)
endif()
