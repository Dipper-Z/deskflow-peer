add_executable(deskflow-peer-ui
  main.cpp
  PeerControlServer.cpp
  PeerControlServer.h
  deskflow-peer-ui.qrc
)

if(WIN32)
  set_target_properties(deskflow-peer-ui PROPERTIES WIN32_EXECUTABLE ON AUTORCC_OPTIONS "--compress-algo;zlib")
  set(EXE_DESCRIPTION "Deskflow Peer local browser control panel")
  set(EXE_ICON "IDI_DESKFLOW ICON DISCARDABLE \"${CMAKE_SOURCE_DIR}/src/apps/res/deskflow.ico\"")
  configure_file(${CMAKE_SOURCE_DIR}/src/apps/res/windows.rc.in ${CMAKE_CURRENT_BINARY_DIR}/peer-ui.rc)
  target_sources(deskflow-peer-ui PRIVATE
    ${CMAKE_SOURCE_DIR}/src/apps/res/deskflow.ico
    ${CMAKE_CURRENT_BINARY_DIR}/peer-ui.rc
  )
endif()

add_dependencies(deskflow-peer-ui deskflow-core)

target_link_libraries(deskflow-peer-ui
  PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Network
)

install(
  TARGETS deskflow-peer-ui
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
