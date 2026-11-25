include(GoogleTest)

add_executable(totem_tests
    test_smoke.cpp
    crypto/test_primitives.cpp
    crypto/test_xwing.cpp
    crypto/test_noise.cpp
    bus/test_value.cpp
    bus/test_bus_events.cpp
    bus/test_wire_codec.cpp
    bus/test_bus_commands.cpp
    bus/test_bus_confirmed.cpp
    hal/test_sim_board.cpp
    hal/test_rev_c_pins.cpp
    hal/test_sim_motion_hub.cpp
    services/test_container.cpp
    services/test_power_service.cpp
    services/test_input_service.cpp
    services/test_mesh_service_rx.cpp
    services/test_mesh_service_tx.cpp
    services/test_mesh_service_trust.cpp
    services/test_mesh_service_session.cpp
    services/test_armory_service.cpp
    services/test_armory_service_security.cpp
    services/test_capture_service.cpp
    services/test_capture_export.cpp
    services/test_security_service.cpp
    services/test_security_latch.cpp
    services/test_wellness_service.cpp
    services/test_wellness_service_privacy.cpp
    ui/test_watch_face.cpp
    ui/test_mesh_screen_model.cpp
    ui/test_armory_screen_model.cpp
    ui/test_wellness_screen_model.cpp
    ui/test_security_screen_model.cpp
    ui/test_capture_screen_model.cpp
    ui/test_tokens.cpp
    ui/test_format.cpp
    ui/test_layout.cpp
    mesh/test_identity.cpp
    mesh/test_contact_store.cpp
    mesh/test_conversation_store.cpp
    mesh/test_wire.cpp
    mesh/test_session.cpp
    mesh/test_session_liveness.cpp
    mesh/test_session_heap.cpp
    mesh/test_contact_card.cpp
    mesh/test_sim_mesh_adapter.cpp
    armory/test_sim_scan_source.cpp
    armory/test_signature_db.cpp
    armory/test_watchlist.cpp
    armory/test_submode_ble.cpp
    armory/test_detection_table.cpp
    armory/test_flockwatch.cpp
    armory/test_flock_signatures.cpp
    armory/test_ble_fingerprint.cpp
    armory/test_odid.cpp
    armory/test_dronewatch.cpp
    armory/test_foxhunter.cpp
    armory/test_sentinel.cpp
    armory/test_trackerwatch.cpp
    armory/test_co_travel.cpp
    armory/test_scan_scheduler.cpp
    capture/test_sim_capture_source.cpp
    capture/test_pcap_writer.cpp
    capture/test_pcapng_writer.cpp
    capture/test_framers.cpp
    capture/test_capture_buffer.cpp
    wellness/test_sim_sensor_source.cpp
    wellness/test_vitals_window.cpp
    wellness/test_rr_artifacts.cpp
    wellness/test_baseline.cpp
    wellness/test_illness_radar.cpp
    wellness/test_thermal_strain.cpp
    wellness/test_readiness.cpp
    wellness/test_fall_gait.cpp
    security/test_trust_machine.cpp
    security/test_confirmation.cpp
    security/test_config_lock.cpp
    security/test_sealed_log.cpp
    security/test_real_sealer.cpp
    security/test_xwing_sealer.cpp
    security/test_device_policy.cpp
    features/test_audit_features.cpp
    drivers/test_axp2101.cpp
)
if(TOTEM_RELEASE)
    # These exercise the two things a release image does not have: SimSealer and plaintext mesh.
    set_source_files_properties(
        security/test_sealed_log.cpp
        services/test_mesh_service_rx.cpp
        services/test_mesh_service_trust.cpp
        services/test_mesh_service_tx.cpp
        PROPERTIES HEADER_FILE_ONLY ON)
    target_sources(totem_tests PRIVATE release/test_release_image.cpp)
endif()
target_link_libraries(totem_tests PRIVATE totem_core mlkem768_owner GTest::gtest_main)
set_source_files_properties(crypto/test_xwing.cpp PROPERTIES
    COMPILE_DEFINITIONS "TOTEM_TEST_VECTORS=\"${CMAKE_CURRENT_SOURCE_DIR}/vectors\"")
gtest_discover_tests(totem_tests)
add_test(NAME SecureBootConfig
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_secure_boot_config.sh)
add_test(NAME SimSealerExcludedFromRelease
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_sim_sealer_release.sh)
# The firmware's ML-KEM build must not contain the owner's half or a generator of its own.
add_test(NAME MlKemDeviceBuildCannotDecapsulate
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_mlkem_device_symbols.sh
                 ${CMAKE_NM} $<TARGET_FILE:mlkem768> $<TARGET_FILE:mlkem768_owner>)
