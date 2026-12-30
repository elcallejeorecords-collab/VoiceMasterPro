# Copia el bundle .vst3 a la carpeta del sistema. Si no hay permisos, solo avisa.
set(DEST "$ENV{CommonProgramFiles}/VST3/VOICE MASTER PRO.vst3")
file(TO_CMAKE_PATH "${DEST}" DEST)
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_directory "${SRC}" "${DEST}"
                RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
if(result EQUAL 0)
    message(STATUS "VST3 instalado en: ${DEST}")
else()
    message(STATUS "Sin permisos para copiar a Common Files. El VST3 esta en: ${SRC}")
    message(STATUS "Copialo a mano o compila desde una consola de Administrador.")
endif()
