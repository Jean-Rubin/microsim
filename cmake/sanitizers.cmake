# Sanitizers pilotés par MICROSIM_SANITIZE (voir CMakePresets.json).
add_library(microsim_sanitizers INTERFACE)

if(MICROSIM_SANITIZE)
  if("thread" IN_LIST MICROSIM_SANITIZE AND "address" IN_LIST MICROSIM_SANITIZE)
    message(FATAL_ERROR "TSan et ASan ne peuvent pas être combinés.")
  endif()
  list(JOIN MICROSIM_SANITIZE "," _sanitizers)
  target_compile_options(microsim_sanitizers INTERFACE
    -fsanitize=${_sanitizers} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_link_options(microsim_sanitizers INTERFACE -fsanitize=${_sanitizers})
endif()
