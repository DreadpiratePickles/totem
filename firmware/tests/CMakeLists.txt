include(GoogleTest)

add_executable(totem_tests
    test_smoke.cpp
    bus/test_value.cpp
    bus/test_bus_events.cpp
    bus/test_bus_commands.cpp
    hal/test_sim_board.cpp
    services/test_container.cpp
    services/test_power_service.cpp
    services/test_input_service.cpp
    services/test_mesh_service_rx.cpp
    services/test_mesh_service_tx.cpp
    services/test_mesh_service_trust.cpp
    ui/test_watch_face.cpp
    ui/test_mesh_screen_model.cpp
    mesh/test_identity.cpp
    mesh/test_contact_store.cpp
    mesh/test_conversation_store.cpp
    mesh/test_wire.cpp
    mesh/test_contact_card.cpp
    mesh/test_sim_mesh_adapter.cpp
    armory/test_sim_scan_source.cpp
    armory/test_signature_db.cpp
    armory/test_watchlist.cpp
)
target_link_libraries(totem_tests PRIVATE totem_core GTest::gtest_main)
gtest_discover_tests(totem_tests)
