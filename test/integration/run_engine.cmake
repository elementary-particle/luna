# Each CTest invocation owns a disposable directory below the build tree.
foreach(required LUNA_APP LUNA_FONT LUNA_CASE LUNA_WORK_DIR LUNA_EXPECTED)
  if(NOT DEFINED ${required})
    message(FATAL_ERROR "Missing ${required}")
  endif()
endforeach()
set(root "${LUNA_WORK_DIR}")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}")
file(COPY "${LUNA_FONT}" DESTINATION "${root}")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/engine/${LUNA_CASE}.lua" DESTINATION "${root}")
if(LUNA_CASE MATCHES "^(coroutine_error_(siblings|resumed)|entry_error_queued)$")
  set(check_task_cleanup ON)
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/task_cleanup.lua" DESTINATION "${root}")
endif()
if(LUNA_CASE STREQUAL "manifest_entry")
  set(identity_args --game-id luna-override-test)
  file(MAKE_DIRECTORY "${root}/content/modules")
  file(WRITE "${root}/content/modules/test.lua" "return {marker = 'vfs-mounted'}")
  file(WRITE "${root}/game.json" [=[
  {"id":"luna-manifest-test","entry":"manifest_entry.lua","mounts":[
    {"type":"directory","path":"content/modules","prefix":"modules","priority":10}
  ]}
  ]=])
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy LUNA_BACKEND=blend2d
    "XDG_DATA_HOME=${root}/data"
    "${LUNA_APP}" --root "${root}" --script "${LUNA_CASE}.lua" ${identity_args}
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
file(WRITE "${root}/stdout.log" "${output}")
file(WRITE "${root}/stderr.log" "${error}")
if(NOT "${result}" STREQUAL "${LUNA_EXPECTED}")
  message(FATAL_ERROR "${LUNA_CASE}: expected exit ${LUNA_EXPECTED}, got ${result}\n${output}\n${error}")
endif()
if(error MATCHES "ERROR: (LeakSanitizer|AddressSanitizer)|runtime error:")
  message(FATAL_ERROR "${LUNA_CASE}: sanitizer failure\n${error}")
endif()
if(LUNA_CASE MATCHES "^(unfinished_frame|returned_frame)$" AND
    NOT error MATCHES "acquired frame must be presented before yielding or returning")
  message(FATAL_ERROR "${LUNA_CASE}: missing frame ownership error\n${error}")
endif()
if(LUNA_CASE STREQUAL "coroutine_error" AND NOT error MATCHES "expected regression-test error")
  message(FATAL_ERROR "${LUNA_CASE}: missing coroutine error\n${error}")
endif()
if(check_task_cleanup)
  if(NOT error MATCHES "expected ${LUNA_CASE}")
    message(FATAL_ERROR "${LUNA_CASE}: missing intended script error\n${error}")
  endif()
  if(NOT output MATCHES "scheduler cleanup complete")
    message(FATAL_ERROR "${LUNA_CASE}: incomplete task cleanup\n${output}\n${error}")
  endif()
endif()
if(LUNA_CASE STREQUAL "manifest_entry")
  if(NOT EXISTS "${root}/data/luna/luna-override-test/user/identity")
    message(FATAL_ERROR "--game-id did not override the manifest storage identity")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
      LUNA_BACKEND=blend2d "XDG_DATA_HOME=${root}/data"
      "${LUNA_APP}" --root "${root}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15)
  file(APPEND "${root}/stdout.log" "\nDefault entry:\n${output}")
  file(APPEND "${root}/stderr.log" "\nDefault entry:\n${error}")
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "manifest default entry failed: ${output}\n${error}")
  endif()
  if(NOT EXISTS "${root}/data/luna/luna-manifest-test/user/identity")
    message(FATAL_ERROR "manifest game id did not isolate user storage")
  endif()
endif()
