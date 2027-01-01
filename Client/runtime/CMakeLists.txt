# Native multiplayer client and launchers. Shared contracts come from Backend/integration.
option(KCD2S_BUILD_GAME_CLIENT "Build native experimental multiplayer adapter" OFF)
if(KCD2S_BUILD_TESTS)
  kcd2s_add_test(NAME runtime.hud_common_events TARGET test_runtime_hud_common_events
    SOURCES hud/tests/common_events_test.cpp)
  kcd2s_add_test(NAME runtime.hud_knockout_clips TARGET test_runtime_hud_knockout_clips
    SOURCES hud/tests/knockout_clips_test.cpp)
  kcd2s_add_test(NAME runtime.lying_awake TARGET test_runtime_lying_awake
    SOURCES knockout/lying_awake_test.cpp)
  kcd2s_add_test(NAME runtime.collision_source TARGET test_runtime_collision_source
    SOURCES combat/collision_source_test.cpp)
  kcd2s_add_test(NAME runtime.material_capacity TARGET test_runtime_material_capacity
    SOURCES characters/tests/material_capacity_test.cpp)
  kcd2s_add_test(NAME runtime.interior_rooms TARGET test_runtime_interior_rooms
    SOURCES prefabs/tests/interior_rooms_test.cpp prefabs/interior_rooms.cpp)
  kcd2s_add_test(NAME runtime.clip_volume_file TARGET test_runtime_clip_volume_file
    SOURCES prefabs/tests/clip_volume_file_test.cpp prefabs/clip_volume_file.cpp)
  kcd2s_add_test(NAME runtime.brush_pose TARGET test_runtime_brush_pose
    SOURCES prefabs/tests/brush_pose_test.cpp)
  kcd2s_add_test(NAME runtime.feature_capacity TARGET test_runtime_feature_capacity
    SOURCES characters/tests/feature_capacity_test.cpp)
  kcd2s_add_test(NAME runtime.pipeline_metrics TARGET test_runtime_pipeline_metrics
    SOURCES characters/tests/pipeline_metrics_test.cpp)
  kcd2s_add_test(NAME runtime.horse_riders TARGET test_runtime_horse_riders
    SOURCES replicas/horse_riders_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.ranged_landings TARGET test_runtime_ranged_landings
    SOURCES ranged/tests/landings_test.cpp ranged/landings.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.stash_lock_view TARGET test_runtime_stash_lock_view
    SOURCES stash/tests/lock_view_test.cpp)
  kcd2s_add_test(NAME runtime.campaign_script_blocks TARGET test_runtime_campaign_script_blocks
    SOURCES campaign/tests/script_blocks_test.cpp)
  kcd2s_add_test(NAME runtime.inventory_connection_start
    TARGET test_runtime_inventory_connection_start
    SOURCES inventory/tests/connection_start_test.cpp)
  kcd2s_add_test(NAME runtime.kettles TARGET test_runtime_kettles
    SOURCES inventory/tests/kettles_test.cpp inventory/kettles.cpp)
  kcd2s_add_test(NAME runtime.worn_item_aging TARGET test_runtime_worn_item_aging
    SOURCES inventory/tests/worn_item_aging_test.cpp)
  kcd2s_add_test(NAME runtime.worn_only TARGET test_runtime_worn_only
    SOURCES appearance/tests/worn_only_test.cpp appearance/worn_only.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.npc_combat_mode TARGET test_runtime_npc_combat_mode
    SOURCES npcs/combat_mode_test.cpp)
  kcd2s_add_test(NAME runtime.npc_ui_restore TARGET test_runtime_npc_ui_restore
    SOURCES npcs/npc_ui_restore_test.cpp)
  kcd2s_add_test(NAME runtime.npc_combat_logic TARGET test_runtime_npc_combat_logic
    SOURCES npcs/tests/npc_combat_logic_test.cpp npcs/npc_health.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.npc_route TARGET test_runtime_npc_route
    SOURCES npcs/npc_route_test.cpp)
  kcd2s_add_test(NAME runtime.package_manifest TARGET test_runtime_package_manifest
    SOURCES dev_tools/launch/tests/package_manifest_test.cpp dev_tools/launch/package_manifest.cpp)
  kcd2s_add_test(NAME runtime.store_copy TARGET test_runtime_store_copy
    SOURCES dev_tools/launch/tests/store_copy_test.cpp dev_tools/launch/store_copy.cpp
    LIBS kcds::launcher)
  kcd2s_add_test(NAME runtime.gog_report TARGET test_runtime_gog_report
    SOURCES identity/tests/gog_report_test.cpp identity/gog_report.cpp)
  kcd2s_add_test(NAME runtime.epic_catalog TARGET test_runtime_epic_catalog
    SOURCES identity/tests/epic_catalog_test.cpp)
  kcd2s_add_test(NAME runtime.game_folder TARGET test_runtime_game_folder
    SOURCES game_folder/tests/game_folder_test.cpp game_folder/game_folder.cpp)
  kcd2s_add_test(NAME runtime.table_patch TARGET test_runtime_table_patch
    SOURCES startup_tables/tests/table_patch_test.cpp startup_tables/table_patch.cpp)
  kcd2s_add_test(NAME runtime.changed_files TARGET test_runtime_changed_files
    SOURCES native_ui/tests/changed_files_test.cpp)
  kcd2s_add_test(NAME runtime.tree_merge TARGET test_runtime_tree_merge
    SOURCES startup_tables/tests/tree_merge_test.cpp startup_tables/tree_merge.cpp)
  kcd2s_add_test(NAME runtime.refit TARGET test_runtime_refit
    SOURCES appearance/refit/tests/refit_test.cpp appearance/refit/skin_file.cpp
            appearance/refit/body_fit.cpp appearance/refit/piece_fit.cpp
            appearance/refit/hanging.cpp appearance/cut/skin_rewrite.cpp)
  kcd2s_add_test(NAME runtime.undrawn_parts TARGET test_runtime_undrawn_parts
    SOURCES appearance/refit/tests/undrawn_parts_test.cpp appearance/refit/undrawn_parts.cpp)
  kcd2s_add_test(NAME runtime.mounted_packs TARGET test_runtime_mounted_packs
    SOURCES appearance/tests/mounted_packs_test.cpp)
  kcd2s_add_test(NAME runtime.cut TARGET test_runtime_cut
    SOURCES appearance/cut/tests/cut_test.cpp appearance/cut/tests/cut_blades_test.cpp appearance/cut/tests/quiet_body_test.cpp appearance/cut/cut_mesh.cpp
            appearance/cut/cut_opening.cpp
            appearance/cut/blade_path.cpp appearance/cut/tests/blade_path_test.cpp
            appearance/cut/tests/cloth_mesh_test.cpp
            appearance/cut/tests/cloth_rest_test.cpp
            appearance/cut/tests/skin_rewrite_test.cpp
            appearance/cut/cloth_mesh.cpp
            appearance/cut/skin_rewrite.cpp appearance/cut/fallen_piece.cpp
            appearance/cut/prepared_cut.cpp appearance/cut/uncovered.cpp
            appearance/cut/tests/uncovered_test.cpp
            appearance/refit/skin_file.cpp studio/cgf_mesh.cpp)
  kcd2s_add_test(NAME runtime.model_shapes TARGET test_runtime_model_shapes
    SOURCES appearance/shape/tests/shape_layers_test.cpp appearance/shape/shape_layers.cpp
            appearance/shape/tests/shape_file_test.cpp appearance/shape/shape_file.cpp
            appearance/shape/tests/over_body_test.cpp appearance/shape/over_body.cpp
            appearance/shape/tests/hung_things_test.cpp appearance/shape/hung_things.cpp
            appearance/shape/tests/weapon_fit_test.cpp appearance/shape/weapon_fit.cpp
            appearance/shape/tests/step_room_test.cpp appearance/shape/step_room.cpp
            appearance/shape/shaped_skin.cpp appearance/cut/uncovered.cpp
            appearance/cut/skin_rewrite.cpp appearance/cut/cut_mesh.cpp
            appearance/cut/cut_opening.cpp appearance/refit/skin_file.cpp
    LIBS kcds::launcher kcd2s::integration)
  kcd2s_add_test(NAME runtime.things TARGET test_runtime_things
    SOURCES appearance/things/tests/thing_test.cpp appearance/things/thing.cpp
            appearance/things/tests/hanging_test.cpp appearance/things/hanging.cpp
            appearance/cut/skin_rewrite.cpp appearance/cut/cut_mesh.cpp
            appearance/cut/cut_opening.cpp appearance/refit/skin_file.cpp)
  kcd2s_add_test(NAME runtime.distance_lod TARGET test_runtime_distance_lod
    SOURCES replicas/distance_lod_policy_test.cpp)
  kcd2s_add_test(NAME runtime.lod_budget_queue TARGET test_runtime_lod_budget_queue
    SOURCES replicas/lod_budget_queue_test.cpp)
  kcd2s_add_test(NAME runtime.level_check_turns TARGET test_runtime_level_check_turns
    SOURCES core/tests/level_check_turns_test.cpp)
  kcd2s_add_test(NAME runtime.movement_listeners TARGET test_runtime_movement_listeners
    SOURCES npcs/movement_listeners_test.cpp)
  kcd2s_add_test(NAME runtime.transform_subscriptions TARGET test_runtime_transform_subscriptions
    SOURCES replicas/transform_subscriptions_test.cpp)
  kcd2s_add_test(NAME runtime.replica_drift TARGET test_runtime_replica_drift
    SOURCES replicas/replica_drift_test.cpp)
  kcd2s_add_test(NAME runtime.replica_turn TARGET test_runtime_replica_turn
    SOURCES replicas/replica_turn_test.cpp)
  kcd2s_add_test(NAME runtime.ladder_hold TARGET test_runtime_ladder_hold
    SOURCES movement/tests/ladder_hold_test.cpp)
  kcd2s_add_test(NAME runtime.ladder_landing TARGET test_runtime_ladder_landing
    SOURCES siege/tests/ladder_landing_test.cpp)
  kcd2s_add_test(NAME runtime.carry_guard TARGET test_runtime_carry_guard
    SOURCES carry/tests/carry_guard_test.cpp)
  kcd2s_add_test(NAME runtime.resources_wait TARGET test_runtime_resources_wait
    SOURCES session/tests/resources_wait_test.cpp)
  kcd2s_add_test(NAME runtime.arm_ik TARGET test_runtime_arm_ik
    SOURCES animation/tests/arm_ik_test.cpp)
  kcd2s_add_test(NAME runtime.bone_stretch TARGET test_runtime_bone_stretch
    SOURCES animation/tests/bone_stretch_test.cpp)
  kcd2s_add_test(NAME runtime.swing TARGET test_runtime_swing
    SOURCES animation/tests/swing_test.cpp)
  kcd2s_add_test(NAME runtime.hand_ik TARGET test_runtime_hand_ik
    SOURCES animation/tests/hand_ik_test.cpp)
  kcd2s_add_test(NAME runtime.replica_hands TARGET test_runtime_replica_hands
    SOURCES weapons/tests/replica_hands_test.cpp)
  kcd2s_add_test(NAME runtime.torch_crouch TARGET test_runtime_torch_crouch
    SOURCES weapons/tests/torch_crouch_test.cpp)
  kcd2s_add_test(NAME runtime.web_world_screen TARGET test_runtime_web_world_screen
    SOURCES ../ui/web/tests/world_screen_test.cpp)
  kcd2s_add_test(NAME runtime.web_frame_slots TARGET test_runtime_web_frame_slots
    SOURCES ../ui/web/tests/frame_slots_test.cpp)
  kcd2s_add_test(NAME runtime.web_key_tracker TARGET test_runtime_web_key_tracker
    SOURCES ../ui/web/tests/key_tracker_test.cpp)
  kcd2s_add_test(NAME runtime.interaction_menu TARGET test_runtime_interaction_menu
    SOURCES interactions/tests/interaction_menu_test.cpp)
  kcd2s_add_test(NAME runtime.creator_stage TARGET test_runtime_creator_stage
    SOURCES character_creator/tests/creator_stage_test.cpp LIBS kcd2s::sdk)
  kcd2s_add_test(NAME runtime.world_texture_match TARGET test_runtime_world_texture_match
    SOURCES render/tests/world_texture_match_test.cpp)
  kcd2s_add_test(NAME runtime.web_audio_level TARGET test_runtime_web_audio_level
    SOURCES web/tests/web_audio_level_test.cpp)
  kcd2s_add_test(NAME runtime.model_slots TARGET test_runtime_model_slots
    SOURCES architect/tests/model_slots_test.cpp)
  kcd2s_add_test(NAME runtime.model_split TARGET test_runtime_model_split
    SOURCES architect/tests/model_split_test.cpp)
  kcd2s_add_test(NAME runtime.snow_cover TARGET test_runtime_snow_cover
    SOURCES winter/tests/snow_cover_test.cpp)
  kcd2s_add_test(NAME runtime.animation_events TARGET test_runtime_animation_events
    SOURCES appearance/tests/animation_events_test.cpp appearance/animation_events.cpp)
  kcd2s_add_test(NAME runtime.first_person_group TARGET test_runtime_first_person_group
    SOURCES appearance/tests/first_person_group_test.cpp)
  kcd2s_add_test(NAME runtime.worn_bags TARGET test_runtime_worn_bags
    SOURCES appearance/tests/worn_bags_test.cpp appearance/worn_bags.cpp)
  kcd2s_add_test(NAME runtime.character_stats TARGET test_runtime_character_stats
    SOURCES hud/character_stats/tests/stat_rows_test.cpp)
  kcd2s_add_test(NAME runtime.hud_parts_shown TARGET test_runtime_hud_parts_shown
    SOURCES hud/tests/parts_shown_test.cpp)
  kcd2s_add_test(NAME runtime.marker_shapes TARGET test_runtime_marker_shapes
    SOURCES markers/tests/marker_shapes_test.cpp markers/marker_shapes.cpp)
  kcd2s_add_test(NAME runtime.objective_match TARGET test_runtime_objective_match
    SOURCES markers/tests/objective_match_test.cpp)
  kcd2s_add_test(NAME runtime.key_places TARGET test_runtime_key_places
    SOURCES keybinds/tests/key_places_test.cpp)
  kcd2s_add_test(NAME runtime.input_names TARGET test_runtime_input_names
    SOURCES keybinds/tests/input_names_test.cpp)
  kcd2s_add_test(NAME runtime.key_chords TARGET test_runtime_key_chords
    SOURCES keybinds/tests/chords_test.cpp)
  kcd2s_add_test(NAME runtime.wheel_pulses TARGET test_runtime_wheel_pulses
    SOURCES input/tests/wheel_pulses_test.cpp)
  kcd2s_add_test(NAME runtime.keybind_conflicts TARGET test_runtime_keybind_conflicts
    SOURCES keybinds/tests/conflict_group_test.cpp)
  kcd2s_add_test(NAME runtime.base64 TARGET test_runtime_base64
    SOURCES files/tests/base64_test.cpp)
  # What the game's profile and KCDS keep of the window mode (display).
  kcd2s_add_test(NAME runtime.window_mode_memory TARGET test_runtime_window_mode_memory
    SOURCES display/tests/window_mode_memory_test.cpp display/window_mode_memory.cpp)
  # The pointer's scale in the borderless window's menus (display).
  kcd2s_add_test(NAME runtime.mouse_scale TARGET test_runtime_mouse_scale
    SOURCES display/tests/mouse_scale_test.cpp)
  # The client's logs stay small on disk (logging).
  kcd2s_add_test(NAME runtime.log_files TARGET test_runtime_log_files
    SOURCES logging/tests/log_files_test.cpp logging/log_files.cpp)
  kcd2s_add_test(NAME runtime.cgf_proxies TARGET test_runtime_cgf_proxies
    SOURCES props/tests/cgf_proxies_test.cpp props/cgf_proxies.cpp)
  # The surface type names an area wall's material takes (props).
  kcd2s_add_test(NAME runtime.wall_materials TARGET test_runtime_wall_materials
    SOURCES props/tests/wall_materials_test.cpp)
  # Where a gliding prop is along its glide or path (props).
  kcd2s_add_test(NAME runtime.glide_path TARGET test_runtime_glide_path
    SOURCES props/tests/glide_path_test.cpp props/glide_path.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.props_shadow_model TARGET test_runtime_props_shadow_model
    SOURCES props/tests/shadow_model_test.cpp)
  # When a hidden preview entity is removed (props).
  kcd2s_add_test(NAME runtime.props_retired_entities TARGET test_runtime_props_retired_entities
    SOURCES props/tests/retired_entities_test.cpp)
  kcd2s_add_test(NAME runtime.layer_catalog TARGET test_runtime_layer_catalog
    SOURCES level/tests/layer_catalog_test.cpp level/layer_catalog.cpp)
  kcd2s_add_test(NAME runtime.zip_read TARGET test_runtime_zip_read
    SOURCES files/tests/zip_read_test.cpp files/zip_read.cpp files/stored_zip.cpp)
  # The KCD1 map's packs and level files (kcd1).
  kcd2s_add_test(NAME runtime.kcd1_level TARGET test_runtime_kcd1_level
    SOURCES kcd1/tests/kcd1_level_test.cpp kcd1/level_files.cpp kcd1/pack_writer.cpp
            kcd1/install.cpp kcd1/terrain_convert.cpp kcd1/entities.cpp kcd1/dice_tables.cpp
            kcd1/xml_text.cpp kcd1/placement.cpp kcd1/procedural_objects.cpp kcd1/showroom.cpp
            kcd1/map_labels.cpp kcd1/map_faces.cpp files/zip_read.cpp files/stored_zip.cpp)
  kcd2s_add_test(NAME runtime.studio_level TARGET test_runtime_studio_level
    SOURCES studio/studio_level_test.cpp studio/studio_level.cpp files/zip_read.cpp
            files/stored_zip.cpp)
  kcd2s_add_test(NAME runtime.animation_samples TARGET test_runtime_animation_samples
    SOURCES characters/tests/animation_samples_test.cpp)
  kcd2s_add_test(NAME runtime.skinning_capacity TARGET test_runtime_skinning_capacity
    SOURCES characters/tests/skinning_capacity_test.cpp)
  kcd2s_add_test(NAME runtime.skinning_metrics TARGET test_runtime_skinning_metrics
    SOURCES characters/tests/skinning_metrics_test.cpp)
  kcd2s_add_test(NAME runtime.motion_index TARGET test_runtime_motion_index
    SOURCES replicas/motion_index_test.cpp)
  kcd2s_add_test(NAME runtime.view_steps TARGET test_runtime_view_steps
    SOURCES camera/tests/view_steps_test.cpp)
  kcd2s_add_test(NAME runtime.free_move TARGET test_runtime_free_move
    SOURCES camera/tests/free_move_test.cpp)
  kcd2s_add_test(NAME runtime.dice_pieces TARGET test_runtime_dice_pieces
    SOURCES dice/tests/dice_pieces_test.cpp)
  kcd2s_add_test(NAME runtime.script_pitch TARGET test_runtime_script_pitch
    SOURCES camera/tests/script_pitch_test.cpp)
  kcd2s_add_test(NAME runtime.remote_ui_role TARGET test_runtime_remote_ui_role
    SOURCES replicas/remote_ui_role_test.cpp replicas/remote_interactor_scope_test.cpp)
  kcd2s_add_test(NAME runtime.retirement_fence TARGET test_runtime_retirement_fence
    SOURCES replicas/retirement_fence_test.cpp)
  kcd2s_add_test(NAME runtime.damage_reports TARGET test_runtime_damage_reports
    SOURCES combat/damage_reports_test.cpp combat/damage_reports.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.replica_wake TARGET test_runtime_replica_wake
    SOURCES knockout/replica_wake_test.cpp knockout/replica_ragdoll_gate_test.cpp
    LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.faint TARGET test_runtime_faint
    SOURCES knockout/faint_test.cpp knockout/faint.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.fall_knockout TARGET test_fall_knockout
    SOURCES knockout/fall_knockout_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.carried_slave TARGET test_runtime_carried_slave
    SOURCES carry/carried_slave_test.cpp)
  kcd2s_add_test(NAME runtime.npc_health TARGET test_runtime_npc_health
    SOURCES npcs/npc_health_test.cpp npcs/npc_health.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.replica_contact TARGET test_runtime_replica_contact
    SOURCES combat/replica_contact_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.look_pose_layer TARGET test_runtime_look_pose_layer
    SOURCES look/look_pose_layer_test.cpp)
  kcd2s_add_test(NAME runtime.clinch_handshake TARGET test_runtime_clinch_handshake
    SOURCES combat/clinch_handshake_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.held_attack_presses TARGET test_runtime_held_attack_presses
    SOURCES combat/held_attack_presses_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.refused_pair TARGET test_runtime_refused_pair
    SOURCES combat/refused_pair_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.reaction_return TARGET test_runtime_reaction_return
    SOURCES combat/reaction_return_test.cpp)
  kcd2s_add_test(NAME runtime.owned_horse TARGET test_runtime_owned_horse
    SOURCES riding/owned_horse_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.ragdoll_pose TARGET test_runtime_ragdoll_pose
    SOURCES riding/ragdoll_pose_test.cpp)
  kcd2s_add_test(NAME runtime.dead_body TARGET test_runtime_dead_body
    SOURCES npcs/dead_body_test.cpp)
  kcd2s_add_test(NAME runtime.dodges TARGET test_runtime_dodges
    SOURCES combat/dodges_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.priced_hits TARGET test_runtime_priced_hits
    SOURCES combat/priced_hits_test.cpp combat/priced_hits.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.correction_blend TARGET test_runtime_correction_blend
    SOURCES local_player/correction_blend_test.cpp)
  kcd2s_add_test(NAME runtime.terrain_settle_area TARGET test_runtime_terrain_settle_area
    SOURCES terrain/settle_area_test.cpp)
  kcd2s_add_test(NAME runtime.local_body TARGET test_runtime_local_body
    SOURCES local_player/local_body_test.cpp local_player/local_body.cpp
    LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.smart_object_floors TARGET test_runtime_smart_object_floors
    SOURCES smart_objects/floor_reach_test.cpp)
  kcd2s_add_test(NAME runtime.alchemy_table TARGET test_runtime_alchemy_table
    SOURCES smart_objects/alchemy_table_test.cpp)
  kcd2s_add_test(NAME runtime.max_column_movie TARGET test_runtime_max_column_movie
    SOURCES inventory/max_column_movie_test.cpp inventory/max_column_movie.cpp)
  kcd2s_add_test(NAME runtime.collider_within TARGET test_runtime_collider_within
    SOURCES level/collider_within_test.cpp)
  kcd2s_add_test(NAME runtime.edit_resent TARGET test_runtime_edit_resent
    SOURCES level/edit_resent_test.cpp)
  kcd2s_add_test(NAME runtime.download_marks TARGET test_runtime_download_marks
    SOURCES install/download_marks_test.cpp install/download_marks.cpp)
  kcd2s_add_test(NAME runtime.remembered_passwords TARGET test_runtime_remembered_passwords
    SOURCES session/remembered_passwords_test.cpp session/remembered_passwords.cpp
    LIBS kcd2s::masterclient)
  kcd2s_add_test(NAME runtime.web_icons TARGET test_runtime_web_icons
    SOURCES web/icons/tests/icons_test.cpp web/icons/dds_picture.cpp web/icons/png_file.cpp)
  kcd2s_add_test(NAME runtime.voice_listener_place TARGET test_runtime_voice_listener_place
    SOURCES voice/listener_place_test.cpp LIBS kcd2s::core)
  kcd2s_add_test(NAME runtime.voice_lipsync TARGET test_runtime_voice_lipsync
    SOURCES voice/tests/voice_lipsync_test.cpp voice/voice_lipsync.cpp LIBS kcds::voice_engine)
  kcd2s_add_test(NAME runtime.hint_width_movie TARGET test_runtime_hint_width_movie
    SOURCES action_hints/hint_width_movie_test.cpp action_hints/hint_width_movie.cpp)
  kcd2s_add_test(NAME runtime.held_map_keys TARGET test_runtime_held_map_keys
    SOURCES action_hints/held_map_keys_test.cpp)
  kcd2s_add_test(NAME runtime.discord_activity TARGET test_runtime_discord_activity
    SOURCES discord/discord_activity_test.cpp)
  kcd2s_add_test(NAME runtime.discord_login TARGET test_runtime_discord_login
    SOURCES identity/discord_callback_test.cpp)
  kcd2s_add_test(NAME runtime.custom_map_state TARGET test_runtime_custom_map_state
    SOURCES maps/tests/custom_map_state_test.cpp)
  kcd2s_add_test(NAME runtime.navmesh_path_buffers TARGET test_runtime_navmesh_path_buffers
    SOURCES world/tests/navmesh_path_buffers_test.cpp)
  kcd2s_add_test(NAME runtime.crash_site TARGET test_runtime_crash_site
    SOURCES crash/tests/crash_site_test.cpp)
  kcd2s_add_test(NAME runtime.engine_stop TARGET test_runtime_engine_stop
    SOURCES core/tests/engine_stop_test.cpp)
  kcd2s_add_test(NAME runtime.navmesh_scheduler TARGET test_runtime_navmesh_scheduler
    SOURCES world/tests/navmesh_scheduler_test.cpp)
  kcd2s_add_test(NAME runtime.memory_pak_registry TARGET test_runtime_memory_pak_registry
    SOURCES assets/tests/memory_pak_registry_test.cpp)
  kcd2s_add_test(NAME runtime.level_marker TARGET test_runtime_level_marker
    SOURCES maps/tests/level_marker_test.cpp files/stored_zip.cpp files/zip_read.cpp)
  kcd2s_add_test(NAME runtime.studio_discovery TARGET test_runtime_studio_discovery
    SOURCES studio/tests/studio_discovery_test.cpp)
endif()
if(WIN32 AND KCD2S_BUILD_TESTS)
  kcd2s_add_test(NAME runtime.payload_link TARGET test_runtime_payload_link
    SOURCES loader_link/tests/payload_link_test.cpp loader_link/payload_link.cpp
    LIBS kcds::loader_abi kcd2s::bridge psapi)
  kcd2s_add_test(NAME runtime.player_stats TARGET test_runtime_player_stats
    SOURCES stats/player_stats_test.cpp stats/player_stats.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.human_overlay TARGET test_runtime_human_overlay
    SOURCES animation/human_overlay_test.cpp animation/human_overlay.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.paired_start TARGET test_runtime_paired_start
    SOURCES animation/paired_start_test.cpp animation/paired_start.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.tag_groups TARGET test_runtime_tag_groups
    SOURCES animation/tag_groups_test.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.quiver_place TARGET test_runtime_quiver_place
    SOURCES animation/quiver_place_test.cpp)
  kcd2s_add_test(NAME runtime.feet_lock_holds TARGET test_runtime_feet_lock_holds
    SOURCES animation/feet_lock_holds_test.cpp)
  kcd2s_add_test(NAME runtime.bone_lengths TARGET test_runtime_bone_lengths
    SOURCES animation/bone_lengths_test.cpp
            appearance/shape/shape_layers.cpp appearance/shape/weapon_fit.cpp
            appearance/shape/shape_file.cpp appearance/shape/step_room.cpp
    LIBS kcds::launcher kcd2s::integration)
  kcd2s_add_test(NAME runtime.pe_sections TARGET test_runtime_pe_sections
    SOURCES core/pe_sections_test.cpp)
  kcd2s_add_test(NAME runtime.int_variable TARGET test_runtime_int_variable
    SOURCES core/int_variable_test.cpp)
  kcd2s_add_test(NAME runtime.game_layouts TARGET test_runtime_game_layouts
    SOURCES core/game_layouts_test.cpp)
  kcd2s_add_test(NAME runtime.body_state TARGET test_runtime_body_state
    SOURCES knockout/body_state_test.cpp knockout/body_state.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.player_commands TARGET test_runtime_player_commands
    SOURCES stats/player_commands_test.cpp stats/player_commands.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.needs TARGET test_runtime_needs
    SOURCES needs/needs_test.cpp needs/needs.cpp LIBS kcd2s::integration)
  kcd2s_add_test(NAME runtime.bug_report TARGET test_runtime_bug_report
    SOURCES bugreport/bug_report_test.cpp bugreport/bug_report.cpp loader_link/payload_link.cpp
    LIBS kcd2s::masterclient kcds::loader_abi kcd2s::bridge psapi)
  kcd2s_add_test(NAME runtime.asset_container TARGET test_runtime_asset_container
    SOURCES assets/asset_container_test.cpp assets/asset_container.cpp LIBS bcrypt)
  kcd2s_add_test(NAME runtime.texture_dds TARGET test_runtime_texture_dds
    SOURCES studio/texture_dds_test.cpp studio/texture_dds.cpp)
  kcd2s_add_test(NAME runtime.cgf_patch TARGET test_runtime_cgf_patch
    SOURCES studio/cgf_patch_test.cpp studio/cgf_patch.cpp)
  kcd2s_add_test(NAME runtime.cgf_mesh TARGET test_runtime_cgf_mesh
    SOURCES studio/cgf_mesh_test.cpp studio/cgf_mesh.cpp)
  kcd2s_add_test(NAME runtime.pack_index TARGET test_runtime_pack_index
    SOURCES studio/pack_index_test.cpp studio/pack_index.cpp)
  kcd2s_add_test(NAME runtime.whip_lash TARGET test_runtime_whip_lash
    SOURCES physical_props/whip_lash_test.cpp physical_props/whip_lash.cpp)
  kcd2s_add_test(NAME runtime.prop_ledges TARGET test_runtime_prop_ledges
    SOURCES props/prop_ledges_test.cpp props/prop_ledges.cpp)
  kcd2s_add_test(NAME runtime.web_key_text TARGET test_runtime_web_key_text
    SOURCES ../ui/web/tests/key_text_test.cpp LIBS user32)
  kcd2s_add_test(NAME runtime.hardware_id TARGET test_runtime_hardware_id
    SOURCES identity/tests/hardware_id_test.cpp identity/hardware_id.cpp identity/sha256.cpp
    LIBS bcrypt advapi32)
endif()
if(WIN32)
  # Seals a zip pak into a .kcdsasset (assets).
  add_executable(kcds-asset-seal assets/seal_tool.cpp assets/asset_container.cpp
                                 identity/hardware_id.cpp identity/sha256.cpp)
  target_link_libraries(kcds-asset-seal PRIVATE bcrypt advapi32)
endif()
if(WIN32 AND KCD2S_BUILD_GAME_CLIENT)
  enable_language(C)
  enable_language(RC)
  # The version block of a client binary (branding/assets/kcds-version.rc.in), as the launcher has:
  # its file version has four numbers, major, minor, patch and the hotfix (0 for a release). Each
  # target gets its own copy with its values (any generator; no resource compiler defines).
  set(kcds_version_hotfix "${PROJECT_VERSION_TWEAK}")
  if(kcds_version_hotfix STREQUAL "")
    set(kcds_version_hotfix 0)
  endif()
  set(KCDS_VERSION_RC_NUMBERS
      "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},${kcds_version_hotfix}")
  function(kcds_version_info target description file_name file_type)
    set(KCDS_FILE_DESCRIPTION "${description}")
    set(KCDS_ORIGINAL_FILENAME "${file_name}")
    set(KCDS_FILE_TYPE "${file_type}")
    set(version_rc "${CMAKE_CURRENT_BINARY_DIR}/version/${target}-version.rc")
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/branding/assets/kcds-version.rc.in" "${version_rc}"
                   @ONLY)
    target_sources(${target} PRIVATE "${version_rc}")
  endfunction()
  set(KCD2S_MINHOOK_DIR "" CACHE PATH "MinHook source root")
  if(NOT EXISTS "${KCD2S_MINHOOK_DIR}/include/MinHook.h")
    message(FATAL_ERROR "KCD2S_MINHOOK_DIR must contain MinHook source")
  endif()
  # The client is a payload: its MinHook calls go to the loader, which owns the game's hooks
  # (Client/loader, loader_link/minhook_bridge.cpp). MinHook's own code is the loader's.
  add_library(kcd2s_runtime_minhook STATIC loader_link/minhook_bridge.cpp loader_link/payload_link.cpp)
  target_include_directories(kcd2s_runtime_minhook PUBLIC ${KCD2S_MINHOOK_DIR}/include)
  target_link_libraries(kcd2s_runtime_minhook PUBLIC kcds::loader_abi kcd2s::bridge psapi)
  set(KCDS_WEBVIEW2_ROOT "" CACHE PATH "Pinned WebView2 SDK root for client resource runtime")
  if(NOT EXISTS "${KCDS_WEBVIEW2_ROOT}/build/native/include/WebView2.h")
    message(FATAL_ERROR "KCDS_WEBVIEW2_ROOT must contain the pinned WebView2 SDK")
  endif()
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  set(resource_runtime_header "${CMAKE_CURRENT_BINARY_DIR}/generated/resource_runtime_html.hpp")
  add_custom_command(OUTPUT "${resource_runtime_header}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/tools/build_resource_runtime.py" "${resource_runtime_header}" --version "${PROJECT_VERSION}"
    DEPENDS "${PROJECT_SOURCE_DIR}/Dev/tools/build_resource_runtime.py"
            "${PROJECT_SOURCE_DIR}/Client/resources/worker.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/runtime.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/entities.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/entity_transfer.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/web.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/loading_screen.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/input.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/screen_effects.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/hud_rects.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/hud.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/chat.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/action_hints.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/action_menu.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/world_map.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/book_picture.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/book.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/vendor_screen.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/sync_channel.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/sync_waits.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/native_ui.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/native_host_movie.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/character_creator.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/creator_panel.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/tutorial_hint.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/noclip.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/local_voice.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/keybinds.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/camera.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/skeleton.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/render.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/vfx.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/lights.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/prefabs.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/collision.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/terrain.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/vegetation.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/catalogue.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/theme.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/glyphs.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/icons.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/marks.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/shell.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/group_copy.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/box_pick.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/story_states.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/collision_layer.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/house_fronts.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/ai_connect.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/ai_commands.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/materials.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/material_work.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/interiors.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/opening.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/arranging.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/tags.cjs"
            "${PROJECT_SOURCE_DIR}/Dev/tools/architect-mcp/models/bytes.cjs"
            "${PROJECT_SOURCE_DIR}/Dev/tools/architect-mcp/models/cgf_writer.cjs"
            "${PROJECT_SOURCE_DIR}/Dev/tools/architect-mcp/models/open_core.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/blender_export.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/server_export.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/movers.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/architect/editor.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/glyphs.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/animation.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/clip_bake.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/animation_tools.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/lash_keys.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/lash_motion.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/lash_design.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/timeline.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/outfits.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/placing.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/shapes.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/camera.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/studio/editor.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/world.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/previews.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/props/catalog.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/props/catalog.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/props/collision.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/props/prefabs.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/doors/door_paths.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/doors/door_models.json"
            "${PROJECT_SOURCE_DIR}/Client/resources/local_npcs.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/gizmos.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/nameplates.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/discord.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/game.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/audio.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/assets.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/follow.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/weapons.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/tabletop.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/placed_seats.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/emotes.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/blips.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/markers/blip_types.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/markers/decals.json"
            "${PROJECT_SOURCE_DIR}/Client/resources/inventory.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/progression.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/buffs.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/sealed_files.cjs"
            "${PROJECT_SOURCE_DIR}/Client/resources/bundle_cache.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/languages/lua_host.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/languages/csharp_host.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/languages/vendor/wasmoon/index.js"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/languages/vendor/wasmoon/glue.wasm"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/services.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/shared_state.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/math.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/camera/shots.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/vfx/vfx_values.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/vfx/catalog.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/world/mesh_categories.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/lights/light_values.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/appearance/appearances.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/npcs/npc_values.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/stats/player_stats.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/posture/player_posture.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/progression/catalog.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/progression/player_progression.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/progression/catalog.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/buffs/catalog.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/buffs/player_buffs.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/buffs/catalog.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/inventory/catalog.cjs"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/inventory/catalog.json"
            "${PROJECT_SOURCE_DIR}/Backend/scripting/runtimes/js/appearance/catalog.json")
  add_executable(kcd2s-resource-runtime ../resources/host_main.cpp
    ../resources/runtime_profiles.cpp ../resources/runtime_files.cpp "${resource_runtime_header}")
  kcds_version_info(kcd2s-resource-runtime "KCD2-Synced resource runtime" "kcd2s-resource-runtime.exe" VFT_APP)
  if(KCD2S_BUILD_TESTS)
    # The runtime's WebView2 profiles never pile up on disk (resources).
    kcd2s_add_test(NAME runtime.resource_profiles TARGET test_runtime_resource_profiles
      SOURCES ../resources/runtime_profiles_test.cpp ../resources/runtime_profiles.cpp
      LIBS kcd2s::integration)
    # The runtime page reads only its own .NET files.
    kcd2s_add_test(NAME runtime.resource_files TARGET test_runtime_resource_files
      SOURCES ../resources/runtime_files_test.cpp ../resources/runtime_files.cpp
      LIBS kcd2s::integration)
  endif()
  # The .NET runtime C# client resources run on, next to the program in dotnet/
  # (Client/resources/runtime_files.hpp). Built when the .NET SDK is installed; without it the
  # client runs JavaScript and Lua resources only.
  find_program(KCDS_DOTNET_EXECUTABLE NAMES dotnet)
  if(KCDS_RELEASE_BUILD AND NOT KCDS_DOTNET_EXECUTABLE)
    message(FATAL_ERROR "A release client needs the .NET SDK for C# resources")
  endif()
  if(KCDS_DOTNET_EXECUTABLE AND Python3_EXECUTABLE)
    add_custom_target(kcds-csharp-host ALL
      COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/tools/build_csharp_host.py"
              --out "$<TARGET_FILE_DIR:kcd2s-resource-runtime>/dotnet"
      COMMENT "C# resource host (.NET WebAssembly)"
      VERBATIM)
    add_dependencies(kcd2s-resource-runtime kcds-csharp-host)
  endif()
  target_include_directories(kcd2s-resource-runtime PRIVATE
    "${KCDS_WEBVIEW2_ROOT}/build/native/include" "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_link_libraries(kcd2s-resource-runtime PRIVATE kcd2s::sdk
    "${KCDS_WEBVIEW2_ROOT}/build/native/x64/WebView2LoaderStatic.lib"
    ole32 oleaut32 shlwapi version advapi32 shell32 user32)
  if(KCD2S_BUILD_TESTS)
    find_program(KCDS_NODE_EXECUTABLE NAMES node)
    if(KCDS_NODE_EXECUTABLE)
      add_test(NAME integration.client_runtime_process
        COMMAND "${KCDS_NODE_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/tools/test_resource_runtime.cjs"
                "$<TARGET_FILE:kcd2s-resource-runtime>")
      set_tests_properties(integration.client_runtime_process PROPERTIES TIMEOUT 40)
      add_test(NAME integration.client_timer_contract
        COMMAND "${KCDS_NODE_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/tools/test_client_timer_contract.cjs"
                "$<TARGET_FILE:kcd2s-resource-runtime>")
      set_tests_properties(integration.client_timer_contract PROPERTIES TIMEOUT 45)
      if(TARGET kcds-csharp-host)
        # A C# client resource in the real runtime, on the .NET files it serves.
        add_test(NAME integration.client_csharp_runtime
          COMMAND "${KCDS_NODE_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/tools/test_resource_runtime_csharp.cjs"
                  "$<TARGET_FILE:kcd2s-resource-runtime>")
        set_tests_properties(integration.client_csharp_runtime PROPERTIES TIMEOUT 60)
      endif()
      if(TARGET kcd2s-server AND TARGET kcd2s-client-resource-probe)
        add_test(NAME integration.entity_resource_roundtrip
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/testkit/entity_resource_roundtrip.py"
                  "$<TARGET_FILE:kcd2s-server>" "$<TARGET_FILE:kcd2s-client-resource-probe>"
                  "$<TARGET_FILE:kcd2s-resource-runtime>" "${KCDS_NODE_EXECUTABLE}")
        set_tests_properties(integration.entity_resource_roundtrip PROPERTIES TIMEOUT 50)
        add_test(NAME integration.state_change_roundtrip
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/testkit/state_change_roundtrip.py"
                  "$<TARGET_FILE:kcd2s-server>" "$<TARGET_FILE:kcd2s-client-resource-probe>"
                  "$<TARGET_FILE:kcd2s-resource-runtime>" "${KCDS_NODE_EXECUTABLE}")
        set_tests_properties(integration.state_change_roundtrip PROPERTIES TIMEOUT 50)
        add_test(NAME integration.player_visibility_roundtrip
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/testkit/player_visibility_roundtrip.py"
                  "$<TARGET_FILE:kcd2s-server>" "$<TARGET_FILE:kcd2s-client-resource-probe>"
                  "$<TARGET_FILE:kcd2s-resource-runtime>" "${KCDS_NODE_EXECUTABLE}")
        set_tests_properties(integration.player_visibility_roundtrip PROPERTIES TIMEOUT 60)
        add_test(NAME integration.guide_scenarios_roundtrip
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/testkit/guide_scenarios_roundtrip.py"
                  "$<TARGET_FILE:kcd2s-server>" "$<TARGET_FILE:kcd2s-client-resource-probe>"
                  "$<TARGET_FILE:kcd2s-resource-runtime>" "${KCDS_NODE_EXECUTABLE}")
        set_tests_properties(integration.guide_scenarios_roundtrip PROPERTIES TIMEOUT 60)
      endif()
    endif()
  endif()
  add_executable(kcd2s-inject-pid dev_tools/inject_pid.cpp)
  add_executable(kcd2s-launch-client dev_tools/launch_client.cpp dev_tools/launch/inject.cpp
                 dev_tools/launch/package_manifest.cpp dev_tools/launch/store_package.cpp
                 dev_tools/launch/store_copy.cpp dev_tools/launch/epic_launch.cpp
                 dev_tools/launch/process_watch.cpp)
  kcds_version_info(kcd2s-launch-client "KCD2-Synced game starter" "kcd2s-launch-client.exe" VFT_APP)
  target_link_libraries(kcd2s-launch-client PRIVATE kcds::launcher shell32 ole32 advapi32)
  # Starting Microsoft Store / Xbox app copies through their package (dev_tools/launch/
  # package_launch.hpp). Off by default: without it such a copy is refused with a clear message.
  option(KCDS_MSSTORE_LAUNCH "Start Microsoft Store / Xbox app copies of the game with the client" OFF)
  if(KCDS_MSSTORE_LAUNCH)
    target_sources(kcd2s-launch-client PRIVATE dev_tools/launch/package_launch.cpp)
    target_compile_definitions(kcd2s-launch-client PRIVATE KCDS_MSSTORE_LAUNCH=1)
  endif()
  # The loading screen rendered into PNGs at the window sizes players have, to check a
  # design change without the game.
  add_executable(kcds-loading-preview dev_tools/loading_preview.cpp branding/loading_screen.cpp)
  # The screen registers its unload step with the loader link (no loader in the preview: the step is
  # kept and never runs).
  target_link_libraries(kcds-loading-preview PRIVATE kcd2s_runtime_minhook d2d1 dwrite windowscodecs
                                                     ole32)
  # The developer launch arguments (a 960x540 window, the game's -devmode) for the local test
  # kit. Off by default: a release build starts the game as the player set it up.
  option(KCDS_DEV_BUILD "Developer build: windowed 960x540 games with -devmode for the test kit" OFF)
  if(KCDS_DEV_BUILD)
    target_compile_definitions(kcd2s-launch-client PRIVATE KCDS_DEV_BUILD=1)
  endif()
  add_library(kcd2s-game-client SHARED game_client.cpp chat/chat_overlay.cpp
              voice/voice_client.cpp voice/voice_lipsync.cpp voice/voice_settings_page.cpp
              voice/voice_settings_page_install.cpp voice/voice_indicator.cpp)
  kcds_version_info(kcd2s-game-client "KCD2-Synced game client" "kcd2s-game-client-v4.dll" VFT_DLL)
  # The test kit's background mode (testing/background_mode.hpp) exists in developer builds only: a
  # released client never gives the foreground away, whatever the environment holds.
  if(KCDS_DEV_BUILD)
    target_compile_definitions(kcd2s-game-client PRIVATE KCDS_DEV_BUILD=1)
  endif()
  # The Asset/Animation Studio's floor, a mesh embedded in the client (studio/studio_floor.hpp).
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  set(studio_floor_header "${CMAKE_CURRENT_BINARY_DIR}/generated/studio_floor_files.hpp")
  add_custom_command(OUTPUT "${studio_floor_header}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Dev/tools/assets/kcds_studio/make_studio_floor.py" "${studio_floor_header}"
    DEPENDS "${PROJECT_SOURCE_DIR}/Dev/tools/assets/kcds_studio/make_studio_floor.py"
            "${PROJECT_SOURCE_DIR}/Dev/tools/assets/blender/kcds_cgf.py")
  target_sources(kcd2s-game-client PRIVATE "${studio_floor_header}")
  # What the features split out of game_client.cpp share (core).
  target_sources(kcd2s-game-client PRIVATE core/log.cpp logging/log_files.cpp core/natives.cpp riding/native_horses.cpp riding/lead_rope.cpp riding/horse_speed_scale.cpp
                                           npcs/native_npcs.cpp knockout/knockout_hooks.cpp
                                           pillory/pillory_hooks.cpp world/world_entity_hooks.cpp
                                           session/server_address.cpp session/server_browser.cpp
                                           session/server_pings.cpp session/address_cards.cpp
                                           session/remembered_passwords.cpp
                                           inventory/inventory_tick.cpp carts/carts_tick.cpp
                                           crafting/crafting_tick.cpp props/previews_tick.cpp
                                           vfx/placed_objects_tick.cpp buffs/buffs_tick.cpp
                                           progression/progression_tick.cpp chat/chat_tick.cpp
                                           hud/hud_calls.cpp siege/siege_tick.cpp
                                           vendors/vendors_tick.cpp replicas/forced_transforms.cpp
                                           stats/stats_tick.cpp movement/movement_mode_tick.cpp
                                           body_state/body_state_tick.cpp input/input_gate.cpp
                                           world/single_player_screens.cpp
                                           session/profile_settings.cpp session/leave_world.cpp
                                           dialogue/dialogue_tick.cpp camera/view_camera.cpp
                                           world/world_queries.cpp weapons/held_weapon.cpp
                                           pickpocket/pickpocket_tick.cpp
                                           carry/body_carry_tick.cpp ranged/shots_tick.cpp
                                           ranged/aim_scripts.cpp
                                           appearance/appearance_tick.cpp markers/marker_hooks.cpp
                                           look/native_look.cpp look/local_look.cpp
                                           replicas/replica_state.cpp replicas/replica_look.cpp
                                           replicas/deferred_moves.cpp replicas/held_items.cpp
                                           knockout/knockout_tick.cpp
                                           stats/player_command_binding.cpp
                                           combat/dodge_relay.cpp testing/test_hooks.cpp
                                           testing/background_mode.cpp
                                           testing/bone_camera.cpp testing/stack_sampler.cpp
                                           testing/fake_movement_probe.cpp testing/nav_listener_probe.cpp testing/prefab_probe.cpp
                                           testing/navmesh_probe.cpp
                                           testing/terrain_probe.cpp testing/dialog_cancel.cpp
                                           prefabs/game_prefabs.cpp prefabs/local_prefabs.cpp
                                           prefabs/prefab_links.cpp
                                           prefabs/prefab_interiors.cpp
                                           prefabs/interior_rooms.cpp prefabs/clip_volume_file.cpp
                                           prefabs/clip_volumes.cpp
                                           terrain/terrain_edits.cpp terrain/terrain_ops.cpp
                                           vegetation/local_vegetation.cpp
                                           collision/local_collision.cpp
                                           props/local_props.cpp
                                           architect/local_mode.cpp
                                           architect/local_level_edits.cpp
                                           architect/level_doors.cpp
                                           architect/level_sounds.cpp
                                           architect/navmesh_bake.cpp
                                           architect/user_assets.cpp
                                           architect/asset_files.cpp
                                           architect/level_properties.cpp
                                           maps/custom_maps.cpp
                                           maps/custom_navmesh.cpp
                                           maps/dlc_levels.cpp
                                           kcd1/kcd1_map.cpp
                                           kcd1/install.cpp
                                           kcd1/level_files.cpp
                                           kcd1/level_pack.cpp
                                           kcd1/pack_writer.cpp
                                           kcd1/terrain_convert.cpp
                                           kcd1/entities.cpp
                                           kcd1/dice_tables.cpp
                                           kcd1/xml_text.cpp
                                           kcd1/placement.cpp
                                           kcd1/procedural_objects.cpp
                                           kcd1/showroom.cpp
                                           kcd1/map_screen.cpp
                                           kcd1/interior_light.cpp
                                           kcd1/map_labels.cpp
                                           kcd1/map_faces.cpp
                                           architect/editor_overlay.cpp
                                           architect/project_store.cpp
                                           architect/editor_pipe.cpp
                                           studio/studio_scene.cpp
                                           studio/studio_level.cpp
                                           files/zip_read.cpp
                                           studio/studio_rope.cpp
                                           studio/studio_whip.cpp
                                           studio/studio_export.cpp
                                           studio/studio_skeleton.cpp
                                           studio/studio_pose.cpp
                                           studio/studio_outfit.cpp
                                           studio/studio_sky.cpp
                                           studio/studio_mesh.cpp
                                           studio/studio_skin.cpp
                                           studio/studio_game_clip.cpp
                                           studio/game_files.cpp
                                           studio/pack_index.cpp
                                           studio/studio_view.cpp
                                           studio/studio_hold.cpp
                                           studio/studio_prop_gizmo.cpp
                                           studio/studio_texture.cpp
                                           studio/studio_saves.cpp
                                           studio/studio_event.cpp
                                           studio/studio_floor.cpp
                                           studio/studio_grid.cpp
                                           studio/texture_dds.cpp
                                           studio/cgf_patch.cpp
                                           studio/cgf_mesh.cpp
                                           pose_animation/joint_turns.cpp
                                           pose_animation/clip_in_place.cpp
                                           pose_animation/player_animations.cpp
                                           lanterns/lantern_pose.cpp lanterns/lantern_light.cpp
                                           pose_animation/hand_grip.cpp
                                           physical_props/rope_prop.cpp
                                           physical_props/cloth.cpp
                                           physical_props/whip_prop.cpp
                                           physical_props/whip_lash.cpp
                                           physical_props/player_props.cpp
                                           assets/memory_paks.cpp
                                           assets/asset_container.cpp
                                           architect/world_look.cpp
                                           architect/level_plants.cpp
                                           architect/level_layers.cpp
                                           terrain/merged_grass.cpp
                                           architect/player_body.cpp
                                           architect/saves.cpp
                                           architect/ai_bridge.cpp
                                           architect/cursor_pick.cpp
                                           carry/carry_orders.cpp riding/rider_diagnostics.cpp
                                           replicas/replica_removal.cpp combat/hit_feedback.cpp
                                           riding/trample.cpp movement/ladder_clips.cpp
                                           combat/hit_reactions.cpp npcs/npc_blows.cpp
                                           replicas/replica_autonomy.cpp
                                           knockout/replica_wake_tick.cpp
                                           combat/reaction_window.cpp combat/defence_timing.cpp
                                           combat/clinch_relay.cpp combat/sync_attacks.cpp
                                           combat/attack_observers.cpp
                                           replicas/replica_fight.cpp body_state/body_snapshot.cpp
                                           hud/combat_hud_hooks.cpp input/input_mode.cpp
                                           combat/player_damage.cpp combat/native_effects.cpp
                                           combat/combat_identity.cpp combat/defence.cpp
                                           combat/combat_input.cpp combat/melee_contacts.cpp
                                           combat/targetable.cpp combat/takedowns.cpp
                                           combat/women_targets.cpp combat/sync_partner_guard.cpp
                                           combat/held_hits.cpp combat/held_harm.cpp
                                           combat/native_actions.cpp
                                           combat/attack_factory.cpp
                                           animation/animation_capture.cpp
                                           replicas/replica_spawn.cpp replicas/remote_ui.cpp
                                           replicas/remote_interactor_lifetime.cpp
                                           replicas/character_retirement.cpp characters/body_collisions.cpp characters/rested_updates.cpp characters/remote_target_scan.cpp characters/skinning_capacity.cpp
                                           characters/skinning_metrics.cpp
                                           characters/frame_metrics.cpp
                                           characters/material_capacity.cpp
                                           characters/pipeline_metrics.cpp
                                           replicas/distance_lod.cpp
                                           session/world_reset.cpp
                                           testing/combat_tests.cpp combat/keep_lock.cpp
                                           replicas/remote_lifecycle.cpp core/engine_loop.cpp
                                           session/network_session.cpp session/resource_files.cpp session/resource_cache.cpp
                                           session/process_hooks.cpp session/ui_time_scale.cpp
                                           core/client_state.cpp
                                           combat/combat_relay_tick.cpp replicas/replica_tick.cpp
                                           movement/ladders_tick.cpp camera/photo_mode_tick.cpp camera/third_person_tick.cpp
                                           animation/animation_orders_tick.cpp
                                           pillory/pillory_tick.cpp doors/doors_tick.cpp
                                           graves/graves_tick.cpp
                                           smart_objects/smart_objects_tick.cpp
                                           stash/body_containers.cpp
                                           knockout/dropped_weapons_tick.cpp
                                           local_player/local_state_tick.cpp
                                           local_player/local_body.cpp
                                           session/world_start.cpp world_map/map_reveal.cpp
                                           body_state/body_state_install.cpp
                                           animation/player_animation_install.cpp
                                           hud/resource_hud_install.cpp
                                           action_hints/action_hints_install.cpp
                                           world_map/world_map_install.cpp
                                           character_creator/creator_install.cpp
                                           replicas/replica_role_install.cpp
                                           seats/seats_install.cpp weapons/weapons_install.cpp
                                           noclip/noclip_install.cpp book/book_install.cpp
                                           keybinds/keybinds_install.cpp
                                           stash/stash_install.cpp vendors/vendors_install.cpp
                                           world/world_clock_install.cpp
                                           winter/snow_stage.cpp
                                           winter/shader_compile.cpp
                                           markers/markers_install.cpp quests/quests_install.cpp
                                           inventory/inventory_install.cpp
                                           appearance/appearance_install.cpp
                                           ground/ground_install.cpp hud/notices_install.cpp
                                           campaign/campaign_scripts.cpp
                                           carry/body_carry_install.cpp
                                           carry/carried_slave_hook.cpp
                                           replicas/replica_guards_install.cpp
                                           ranged/aim_install.cpp
                                           pickpocket/pickpocket_install.cpp
                                           physics/physics_install.cpp
                                           native_ui/native_ui_install.cpp
                                           props/props_install.cpp
                                           crafting/crafting_install.cpp
                                           gizmos/gizmos_install.cpp
                                           nameplates/nameplates_install.cpp
                                           combat/combat_natives_install.cpp
                                           combat/guard_opponent.cpp
                                           riding/rider_install.cpp riding/town_gait.cpp riding/horse_inventory_guard.cpp
                                           session/session_guards_install.cpp
                                           knockout/knockout_install.cpp
                                           progression/progression_install.cpp
                                           movement/movement_install.cpp
                                           world/single_player_screens_install.cpp
                                           stats/stats_install.cpp core/engine_natives.cpp
                                           core/startup_targets.cpp
                                           animation/animation_targets.cpp
                                           replicas/replica_targets.cpp
                                           combat/combat_targets.cpp look/look_install.cpp
                                           input/input_install.cpp chat/chat_install.cpp
                                           core/game_module.cpp core/signature_store.cpp core/hook_batch.cpp session/early_hooks.cpp
                                           game_mods/game_mods.cpp
                                           hud/hud_checks.cpp core/frame.cpp)
  add_dependencies(kcd2s-game-client kcd2s-resource-runtime)
  # MH_EnableHook joins the start's batch in all of the game client's own sources (hook_batch.hpp).
  target_compile_options(kcd2s-game-client PRIVATE
                         /FI${CMAKE_CURRENT_SOURCE_DIR}/core/hook_batch.hpp)
  set_target_properties(kcd2s-game-client PROPERTIES OUTPUT_NAME kcd2s-game-client-v4)
  target_link_libraries(kcd2s-game-client PRIVATE kcds::voice_engine)
  include(${CMAKE_SOURCE_DIR}/Client/voice/steamaudio.cmake)
  add_custom_command(TARGET kcd2s-game-client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${KCDS_STEAMAUDIO_DLL}"
            "$<TARGET_FILE_DIR:kcd2s-game-client>/phonon.dll")
  target_link_libraries(kcd2s-game-client PRIVATE kcd2s::integration kcd2s_runtime_minhook ws2_32 psapi d3d11 d3d12 dxgi d2d1 dwrite
                        windowscodecs shell32 ole32)
  # In-game server browser: native main-menu hooks, the in-frame page compositor and
  # the page protocol over the master server list.
  target_link_libraries(kcd2s-game-client PRIVATE kcds::menu_native kcds::menu_compositor
                        kcd2s::masterclient kcd2s::wire version)
  # The server browser page is loaded from ui/menu next to the DLL.
  add_custom_command(TARGET kcd2s-game-client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/Client/ui/menu"
            "$<TARGET_FILE_DIR:kcd2s-game-client>/ui/menu")
  # Native crash reporting (crash/): settings handed over by the launcher; the
  # backend and crashpad_handler.exe only with KCDS_ENABLE_SENTRY.
  target_sources(kcd2s-game-client PRIVATE crash/crash_reporting.cpp crash/crash_context.cpp)
  # The download mark taken off the client's own programs (install/), so SmartScreen does not
  # stop the web views' helper.
  target_sources(kcd2s-game-client PRIVATE install/download_marks.cpp)
  # The running game's install folder, for Steam/Epic/GOG and Microsoft Store layouts alike.
  target_sources(kcd2s-game-client PRIVATE game_folder/game_folder.cpp)
  # In-game bug reports (bugreport/): the ESC menu's Report a bug, signed, to the KCDS Discord bot.
  target_sources(kcd2s-game-client PRIVATE bugreport/bug_report.cpp)
  # The game's videos (video/): no frame skipping, whose catch-up wait could hang the game.
  target_sources(kcd2s-game-client PRIVATE video/bink_skip.cpp)
  # Runtime branding (branding/): our asset pak and startup settings, applied in memory only in a
  # process started by our launcher; the game installation is never written to.
  target_sources(kcd2s-game-client PRIVATE branding/runtime_branding.cpp branding/splash.cpp
                                           branding/watermark.cpp branding/window_icon.cpp
                                           branding/editor_chrome.cpp
                                           branding/loading_screen.cpp
                                           branding/loading_tail.cpp
                                           branding/assets/kcds-game-client.rc)
  target_link_libraries(kcd2s-game-client PRIVATE gdiplus windowscodecs ole32 crypt32)
  # The watermark's mark is built into the client: its PNG becomes a byte list.
  set(KCDS_WATERMARK_MARK "${CMAKE_CURRENT_SOURCE_DIR}/branding/assets/kcds-watermark-mark.png")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KCDS_WATERMARK_MARK}")
  file(READ "${KCDS_WATERMARK_MARK}" kcds_watermark_hex HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," kcds_watermark_bytes "${kcds_watermark_hex}")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/kcds_watermark_mark.inc"
       "${kcds_watermark_bytes}\n")
  target_include_directories(kcd2s-game-client PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  # World Architect's MCP server for AI assistants (architect/ai_bridge.hpp), next to the DLL: the
  # editor's AI tab shows its path.
  add_custom_command(TARGET kcd2s-game-client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/Dev/tools/architect-mcp"
            "$<TARGET_FILE_DIR:kcd2s-game-client>/architect-mcp")
  # The start splash overlay, loaded from assets/ next to the DLL.
  add_custom_command(TARGET kcd2s-game-client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/branding/assets/kcds-splash-overlay.png"
            "$<TARGET_FILE_DIR:kcd2s-game-client>/assets/kcds-splash-overlay.png")
  # Several game processes side by side (instances/): the exe's single-instance check is bypassed
  # in memory only, never in KingdomCome.exe on disk.
  target_sources(kcd2s-game-client PRIVATE instances/multiple_instances.cpp)
  # Resource web views (web): the client resources' Web global on CEF. The CEF
  # runtime and kcds-web-helper.exe are copied next to the DLL.
  target_sources(kcd2s-game-client PRIVATE web/resource_web.cpp web/icons/item_icons.cpp
    web/icons/dds_picture.cpp web/icons/png_file.cpp)
  # The web views' sound: the player's Browser volume and the server's share (web).
  target_sources(kcd2s-game-client PRIVATE web/web_audio.cpp)
  # The borderless window in the game's own Window mode row (display).
  target_sources(kcd2s-game-client PRIVATE display/window_mode.cpp display/window_mode_memory.cpp
                                           display/display_install.cpp)
  # Key bindings and Controls of client resources (input); scripted game input for
  # live tests (KCDS_TEST_HOOKS only).
  target_sources(kcd2s-game-client PRIVATE input/resource_input.cpp input/pad_buttons.cpp
                                           input/cursor_style.cpp
                                           input/bow_input_probe.cpp
                                           input/scripted_input.cpp
                                           input/focus_release.cpp
                                           input/cuffs.cpp
                                           input/frozen.cpp
                                           input/interaction_rules.cpp
                                           lobby/lobby.cpp)
  # The game's HUD for client resources (hud).
    target_sources(kcd2s-game-client PRIVATE hud/engine_script.cpp hud/resource_hud.cpp
                                           hud/held_settings.cpp
                                           hud/monologue.cpp hud/story_cutscenes.cpp
                                           hud/character_stats/character_stats.cpp)
  # The server's conversations in the game's own dialogue list (dialogue).
  target_sources(kcd2s-game-client PRIVATE dialogue/dialogue_list.cpp dialogue/game_dialogs.cpp
                                           dialogue/dialog_twin_guard.cpp)
  # The server's vendors on the game's own shop screen and its haggle (vendors/, and
  # 0.4.1).
  target_sources(kcd2s-game-client PRIVATE vendors/vendor_screen.cpp vendors/vendor_haggle.cpp)
  # The Chat global and the reserved chat events of client resources (chat).
  target_sources(kcd2s-game-client PRIVATE chat/resource_chat.cpp)
  # ActionHint of client resources (action_hints).
  target_sources(kcd2s-game-client PRIVATE action_hints/resource_action_hints.cpp
                                           action_hints/hint_width.cpp
                                           action_hints/hint_width_movie.cpp)
  # Robbing another player with the game's own pickpocketing (pickpocket).
  target_sources(kcd2s-game-client PRIVATE pickpocket/pickpocket.cpp)
  # Whether solid geometry lies between two points, with the game's own ray test (physics/).
  target_sources(kcd2s-game-client PRIVATE physics/line_of_sight.cpp)
  # The rays the server asks this game to trace (physics).
  target_sources(kcd2s-game-client PRIVATE physics/world_raycast.cpp)
  # The client scripts' own rays, spheres and camera pose (physics).
  target_sources(kcd2s-game-client PRIVATE physics/local_world.cpp)
  # The use key on a server NPC (npcs).
  target_sources(kcd2s-game-client PRIVATE npcs/npc_use.cpp)
  # The client scripts' own prop previews (props).
  target_sources(kcd2s-game-client PRIVATE props/local_previews.cpp)
  # The tools the game puts in the local player's hands, for everyone (animation).
  target_sources(kcd2s-game-client PRIVATE animation/hand_props.cpp)
  target_sources(kcd2s-game-client PRIVATE lockpicking/lockpicking.cpp)
  # WorldMap, Compass and Travel of client resources (world_map).
  target_sources(kcd2s-game-client PRIVATE world_map/resource_world_map.cpp
                                           world_map/map_discover.cpp
                                           world_map/travel_check.cpp)
  # Book of client resources (book).
  target_sources(kcd2s-game-client PRIVATE book/resource_book.cpp)
  # Held props of remote players (props).
  target_sources(kcd2s-game-client PRIVATE props/held_props.cpp props/prop_entity.cpp)
  # Appearance of players: worn clothing and character components (appearance).
  target_sources(kcd2s-game-client PRIVATE appearance/brand.cpp appearance/components.cpp appearance/female_skeleton.cpp
                                           appearance/animation_events.cpp
                                           appearance/player_skeleton.cpp
                                           appearance/disguise.cpp
                                           appearance/script_gender.cpp
                                           appearance/first_person_head.cpp
                                           appearance/grime.cpp appearance/outfit.cpp
                                           appearance/unisex_clothing.cpp
                                           appearance/visibility.cpp appearance/worn_bags.cpp
                                           appearance/worn_only.cpp
                                           appearance/skin_binding.cpp
                                           appearance/skin_binding_install.cpp
                                           appearance/skin_buffers.cpp
                                           appearance/head_pieces.cpp
                                           appearance/cut/blade_path.cpp
                                           appearance/cut/cloth_mesh.cpp
                                           appearance/cut/cut_mesh.cpp
                                           appearance/cut/cut_opening.cpp
                                           appearance/cut/fallen_piece.cpp
                                           appearance/cut/loose_pieces.cpp
                                           appearance/cut/prepared_cut.cpp
                                           appearance/cut/skin_rewrite.cpp
                                           appearance/cut/uncovered.cpp
                                           appearance/cut/cut_setting.cpp
                                           appearance/cut/worn_cut.cpp
                                           appearance/cut/worn_skin.cpp
                                           appearance/game_skins.cpp
                                           appearance/inventory_figure.cpp
                                           appearance/shape/shape_file.cpp
                                           appearance/shape/shape_files.cpp
                                           appearance/shape/shape_layers.cpp
                                           appearance/shape/hung_things.cpp
                                           appearance/shape/over_body.cpp
                                           appearance/shape/shaped_skin.cpp
                                           appearance/shape/weapon_fit.cpp
                                           appearance/shape/step_room.cpp
                                           appearance/shape/worn_shape.cpp
                                           appearance/things/hanging.cpp
                                           appearance/things/thing.cpp
                                           appearance/things/worn_things.cpp
                                           appearance/refit/skin_file.cpp
                                           appearance/refit/body_fit.cpp
                                           appearance/refit/piece_fit.cpp
                                           appearance/refit/hanging.cpp
                                           appearance/refit/undrawn_parts.cpp
                                           appearance/refit/worn_pieces.cpp)
  # Replicas leave the player role to the local player (replicas), stay out of the AI
  # LOD update and go without the game's combat queueing animations into them; the actor LOD
  # budget takes only queued actors it can.
  target_sources(kcd2s-game-client PRIVATE replicas/local_player_role.cpp replicas/lod_guard.cpp
                                           replicas/removal_guard.cpp
                                           replicas/lod_budget_guard.cpp
                                           npcs/movement_listener_guard.cpp)
  # A seat a player sits on is taken on every client (seats).
  target_sources(kcd2s-game-client PRIVATE seats/seat_reservations.cpp)
  # In a bed the player stays lying until Get up (beds).
  target_sources(kcd2s-game-client PRIVATE beds/stay_in_bed.cpp)
  # Seated players do not push or block each other's bodies.
  target_sources(kcd2s-game-client PRIVATE seats/seat_collisions.cpp)
  # Weapons drawn on replicas as by their owners (weapons).
  target_sources(kcd2s-game-client PRIVATE weapons/drawn_weapons.cpp)
  # The client resources' Weapons: the local player's weapon set and torch (weapons).
  target_sources(kcd2s-game-client PRIVATE weapons/weapon_set.cpp)
  # Portable identity of the observed human overlay assets (animation).
  target_sources(kcd2s-game-client PRIVATE animation/human_overlay.cpp)
  # The server's playAnimation on the local player's body, by the game's Mannequin.
  target_sources(kcd2s-game-client PRIVATE animation/player_animation.cpp
                                           animation/animation_props.cpp
                                           animation/upper_body.cpp
                                           animation/feet_lock.cpp
                                           animation/no_gravity.cpp
                                           animation/pointing.cpp
                                           animation/bone_lengths.cpp
                                           animation/joint_swings.cpp
                                           animation/hand_targets.cpp
                                           animation/skeleton_info.cpp
                                           animation/female_retarget.cpp
                                           animation/paired_start.cpp)
  # Shots with bows and crossbows seen by everyone (ranged).
  target_sources(kcd2s-game-client PRIVATE ranged/shots.cpp ranged/landings.cpp ranged/aim.cpp)
  # The local player's swing meeting something solid that is not a body (weapon_hits).
  target_sources(kcd2s-game-client PRIVATE weapon_hits/weapon_hits.cpp
                                           weapon_hits/weapon_hits_tick.cpp)
  # The name the local player connects under (identity).
  target_sources(kcd2s-game-client PRIVATE identity/nickname.cpp identity/licence_pass.cpp identity/discord_login.cpp
                                         identity/epic_licence.cpp identity/xbox_licence.cpp
                                         identity/gog_report.cpp identity/gog_install_win.cpp
                                         identity/hardware_id.cpp identity/sha256.cpp)
  target_link_libraries(kcd2s-game-client PRIVATE bcrypt wintrust crypt32)
  # Optional official Microsoft GDK headers and its static xgameruntime.lib (no DLL imports: it
  # reaches the runtime a Microsoft Store game has already loaded, which exports no XStore
  # function by name). Non-GDK builds explicitly report Xbox proof unavailable.
  set(KCDS_GDK_INCLUDE_DIR "" CACHE PATH "Official Microsoft GDK Windows include directory")
  set(KCDS_GDK_LIBRARY "" CACHE FILEPATH "The official Microsoft GDK x64 xgameruntime.lib")
  if(KCDS_GDK_INCLUDE_DIR)
    if(NOT EXISTS "${KCDS_GDK_INCLUDE_DIR}/XStore.h")
      message(FATAL_ERROR "KCDS_GDK_INCLUDE_DIR must contain the official XStore.h")
    endif()
    if(NOT KCDS_GDK_LIBRARY)
      set(KCDS_GDK_LIBRARY "${KCDS_GDK_INCLUDE_DIR}/../lib/xgameruntime.lib")
    endif()
    if(NOT EXISTS "${KCDS_GDK_LIBRARY}")
      message(FATAL_ERROR "KCDS_GDK_LIBRARY must name the official x64 xgameruntime.lib")
    endif()
    target_include_directories(kcd2s-game-client PRIVATE "${KCDS_GDK_INCLUDE_DIR}")
    target_link_libraries(kcd2s-game-client PRIVATE "${KCDS_GDK_LIBRARY}")
    target_compile_definitions(kcd2s-game-client PRIVATE KCDS_WITH_GDK_PROOF=1)
  endif()
  # The local player's stats and the server's setStat (stats).
  target_sources(kcd2s-game-client PRIVATE stats/player_stats.cpp)
  # Native damage reports retain receipt order while projectile verdicts are pending.
  target_sources(kcd2s-game-client PRIVATE combat/damage_reports.cpp)
  # The game's own price of another player's blow and its re-price for a ruling.
  target_sources(kcd2s-game-client PRIVATE combat/priced_hits.cpp)
  target_sources(kcd2s-game-client PRIVATE stats/player_commands.cpp)
  # The game's sleep and food needs turned off by the server (needs).
  target_sources(kcd2s-game-client PRIVATE needs/needs.cpp)
  # The pace rule a server puts on the local player (movement).
  target_sources(kcd2s-game-client PRIVATE movement/movement_mode.cpp movement/walk_default.cpp
                                           movement/shared_ladders.cpp)
  # How the players' bodies stand and move: posture and Mannequin tags (body_state).
  target_sources(kcd2s-game-client PRIVATE body_state/body_readings.cpp)
  # The local player's progression, reported to the server (progression).
  target_sources(kcd2s-game-client PRIVATE progression/progression_report.cpp
                                           progression/progression_orders.cpp
                                           progression/xp_gate.cpp
                                           progression/perk_gate.cpp
                                           progression/replica_soul.cpp)
  # The status effects on the local player's body (buffs) and the owners' fighting
  # buffs on their replicas, the resources' own buffs and the server's
  # buffs on horses.
  target_sources(kcd2s-game-client PRIVATE buffs/player_buffs.cpp buffs/replica_buffs.cpp
                                           buffs/custom_buffs.cpp buffs/horse_buffs.cpp)
  # The game's NPCs kept out until they are synced (npcs/, 0.2.0).
  target_sources(kcd2s-game-client PRIVATE npcs/npc_suppression.cpp npcs/npc_body.cpp
                                         npcs/npc_speech.cpp npcs/local_npcs.cpp
                                         npcs/npc_health.cpp npcs/npc_walk.cpp npcs/real_movement.cpp
                                         npcs/carcass_prompts.cpp npcs/stuck_teleport.cpp
                                         npcs/npc_attack.cpp npcs/npc_barks.cpp)
  # Resource actions in the game's key binding settings, kept per server (keybinds).
  target_sources(kcd2s-game-client PRIVATE keybinds/keybind_screen.cpp keybinds/keybind_store.cpp
                                           keybinds/keybinds.cpp keybinds/bound_keys.cpp)
  # NoClip's free camera (noclip).
  target_sources(kcd2s-game-client PRIVATE camera/anchor_view.cpp camera/photo_mode.cpp noclip/free_camera.cpp)
  # The game's third-person camera on F5, under the server's ThirdPerson mode (camera).
  target_sources(kcd2s-game-client PRIVATE camera/third_person.cpp camera/camera_setting.cpp)
  # Free movement: the body turns to the movement keys, the camera keeps its heading (camera).
  target_sources(kcd2s-game-client PRIVATE camera/free_move.cpp camera/mouse_turn.cpp)
  # The server's scripted camera shots (camera).
  target_sources(kcd2s-game-client PRIVATE camera/camera_shot.cpp)
  target_sources(kcd2s-game-client PRIVATE camera/view_shake.cpp)
  # Free look: the head and camera turn, the body does not (camera).
  target_sources(kcd2s-game-client PRIVATE camera/free_look.cpp)
  # Render.view: a picture from any camera, the player's view kept (render).
  target_sources(kcd2s-game-client PRIVATE render/render_view.cpp)
  # Web views drawn into the texture of a screen model in the world (render).
  target_sources(kcd2s-game-client PRIVATE render/world_textures.cpp)
  # The game's render-resource release lists: no hang when a map unloads (render).
  target_sources(kcd2s-game-client PRIVATE render/release_flush_guard.cpp)
  # A player in the game's pillory, put there and taken out by the server (pillory).
  target_sources(kcd2s-game-client PRIVATE pillory/pillory.cpp)
  # The level's doors, kept in step with the server (doors).
  target_sources(kcd2s-game-client PRIVATE doors/doors.cpp)
  # The level's graves, dug out and filled in step with the server (graves).
  target_sources(kcd2s-game-client PRIVATE graves/graves.cpp)
  # The smart objects scripts place, the game's prefabs built natively (smart_objects).
  target_sources(kcd2s-game-client PRIVATE smart_objects/placed_smart_objects.cpp
                                           smart_objects/alchemy_table.cpp
                                           smart_objects/floor_reach.cpp
                                           smart_objects/nested_prefabs.cpp)
  # The server's level edits: level entities and brushes hidden or moved (level).
  target_sources(kcd2s-game-client PRIVATE level/level_edits.cpp level/story_layers.cpp
                                           level/layer_catalog.cpp level/model_parts.cpp)
  # The level's animated gates, moved as the server has them (gates).
  target_sources(kcd2s-game-client PRIVATE gates/gates.cpp gates/series.cpp)
  # The game's tutorial hint with a resource's content (hud).
  target_sources(kcd2s-game-client PRIVATE hud/tutorial_hint.cpp)
  # The game's notice of items the server gave (hud).
  target_sources(kcd2s-game-client PRIVATE hud/item_notice.cpp hud/level_up_notice.cpp
                                         hud/game_texts.cpp)
  # The game's speech bubbles over a head (hud/, Npc.say).
  target_sources(kcd2s-game-client PRIVATE hud/speech_bubbles.cpp)
  # The resources' interactions on things in the world (interactions).
  target_sources(kcd2s-game-client PRIVATE interactions/world_interactions.cpp
                                           interactions/talk_prompts.cpp
                                           interactions/station_prompts.cpp
                                           riding/whistle.cpp)
  # The server's siege engines: their props, cycle, use and shots (siege).
  target_sources(kcd2s-game-client PRIVATE siege/siege_engines.cpp)
  # The server's siege ladders and stone piles (siege).
  target_sources(kcd2s-game-client PRIVATE siege/siege_ladders.cpp siege/stone_piles.cpp)
  # The CharacterCreator's stage (character_creator).
  target_sources(kcd2s-game-client PRIVATE character_creator/creator_stage.cpp)
  # NativeUI of client resources (native_ui).
  target_sources(kcd2s-game-client PRIVATE native_ui/native_ui.cpp native_ui/menu_pages.cpp
                                           files/stored_zip.cpp)
  target_link_libraries(kcd2s-game-client PRIVATE kcds::web)
  add_dependencies(kcd2s-game-client kcds-web-helper)
  kcds_ship_cef(kcd2s-game-client)
  add_custom_command(TARGET kcd2s-game-client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:kcds-web-helper>"
            "$<TARGET_FILE_DIR:kcd2s-game-client>")
  # Knock-out instead of death in a server world (knockout/): the local player is knocked out by
  # a lethal hit and stays down until a resource revives it. The game's exhaustion
  # faint is told apart from it, and replicas never faint by their own games.
  target_sources(kcd2s-game-client PRIVATE knockout/knockout.cpp knockout/body_state.cpp
                                           knockout/game_over.cpp knockout/soul_death.cpp
                                           knockout/dropped_weapons.cpp knockout/faint.cpp
                                           knockout/replica_faint.cpp)
  # Players fighting players call no guards (crime): a fight whose participants are
  # all players files no crime report.
  target_sources(kcd2s-game-client PRIVATE crime/pvp_crime.cpp)
  # A rider stays seated on its horse (riding/): the posture state keeps the horse body position
  # while the actor is mounted, and a rider's horse reservation survives the horse going out of
  # the game's reach. A horse the server gives the local player is its own horse.
  target_sources(kcd2s-game-client PRIVATE riding/seated_body.cpp riding/horse_reservation.cpp
                                           riding/player_horse.cpp riding/horse_capacity.cpp
                                           riding/horse_inspect.cpp riding/horse_saddlebags.cpp
                                          riding/horse_tack.cpp)
  # The inventory the server holds, shown by the game's own (inventory).
  target_sources(kcd2s-game-client PRIVATE inventory/stock_projection.cpp inventory/item_names.cpp inventory/item_types.cpp
                                           inventory/item_overrides.cpp inventory/equipped_weight.cpp
                                           inventory/max_column.cpp inventory/row_names.cpp
                                           inventory/worn_item_aging.cpp
                                           inventory/no_player_inventory.cpp
                                           inventory/max_column_movie.cpp
                                           inventory/inventory_use.cpp inventory/quickslots.cpp
                                           inventory/item_actions.cpp
                                           inventory/kettles.cpp
                                           ground/ground_items.cpp stash/stashes.cpp)
  # The world clock the server sets (world).
  target_sources(kcd2s-game-client PRIVATE world/world_clock.cpp world/world_weather.cpp
                                           world/fog.cpp session/load_progress.cpp
                                           world/trespass.cpp world/interior.cpp
                                           world/navmesh_holes.cpp world/navmesh_paths.cpp
                                           world/random_events.cpp)
  # The local player attached to another (attach).
  target_sources(kcd2s-game-client PRIVATE attach/player_attach.cpp)
  # The markers and blips the server shows (markers).
  target_sources(kcd2s-game-client PRIVATE markers/world_markers.cpp markers/marker_shapes.cpp
                                           markers/blips.cpp markers/map_quest_marks.cpp
                                           markers/local_decals.cpp)
  # The quests the server writes into the journal (quests).
  target_sources(kcd2s-game-client PRIVATE quests/quests.cpp quests/journal.cpp)
  target_sources(kcd2s-game-client PRIVATE crafting/recipe_tables.cpp)
  target_sources(kcd2s-game-client PRIVATE crafting/workpiece_guard.cpp crafting/book_slot.cpp)
  # A server's own table patches (perks, a mod's items and clothing), read with the game's
  # tables at its next start (startup_tables).
  target_sources(kcd2s-game-client PRIVATE startup_tables/startup_tables.cpp
                                             startup_tables/table_patch.cpp
                                             startup_tables/tree_merge.cpp)
  target_sources(kcd2s-game-client PRIVATE crafting/smithing.cpp crafting/alchemy.cpp
                                             crafting/station_clips.cpp
                                             crafting/emitters.cpp crafting/sounds.cpp
                                             crafting/grinding.cpp crafting/hand_effects.cpp
                                             crafting/permits.cpp preparing/preparing.cpp)
  # Dice matches between two players at the game's own dice table (dice).
  target_sources(kcd2s-game-client PRIVATE dice/dice_table.cpp dice/dice_tick.cpp
                                             dice/dice_install.cpp dice/dice_badges.cpp
                                             dice/dice_sit.cpp)
  # Herb gathering through the server (gathering).
  target_sources(kcd2s-game-client PRIVATE gathering/herbs.cpp gathering/gathering_tick.cpp
                                             gathering/gathering_install.cpp)
  # How the stew pots look, as the server keeps them (cookpot).
  target_sources(kcd2s-game-client PRIVATE cookpot/pot_looks.cpp cookpot/cookpot_tick.cpp
                                             cookpot/cookpot_install.cpp
                                             cookpot/kettle_state.cpp)
  # The props and particle effects the server places (props/, vfx).
  target_sources(kcd2s-game-client PRIVATE props/placed_props.cpp props/prop_physics.cpp
                                           props/model_collision.cpp props/cgf_proxies.cpp
                                           props/prop_ledges.cpp props/glide_path.cpp
                                           props/wall_materials.cpp
                                           vfx/placed_effects.cpp
                                           vfx/local_effects.cpp)
  # The point lights the server and the client scripts place (lights).
  target_sources(kcd2s-game-client PRIVATE lights/lights.cpp lights/lights_tick.cpp)
  # The carts and wagons the server places (carts).
  target_sources(kcd2s-game-client PRIVATE carts/placed_carts.cpp carts/cart_horses.cpp)
  # The player's prop previews and placement, and the server's gizmos (props/, gizmos/, issues).
  target_sources(kcd2s-game-client PRIVATE props/ghosts.cpp props/placer.cpp gizmos/gizmos.cpp)
  target_sources(kcd2s-game-client PRIVATE nameplates/nameplates.cpp nameplates/nameplate_paint.cpp
                                           nameplates/presented_frame.cpp hud/hud_text.cpp)
  target_sources(kcd2s-game-client PRIVATE discord/discord_presence.cpp)
  target_sources(kcd2s-game-client PRIVATE audio/resource_audio.cpp audio/audio_install.cpp
                                          audio/voice_files.cpp)
  target_sources(kcd2s-game-client PRIVATE follow/follow.cpp follow/follow_install.cpp)
  target_sources(kcd2s-game-client PRIVATE npcs/reactions/dress_cover.cpp
    npcs/reactions/dress_cover_install.cpp)
  # Items carried in the arms (carry).
  target_sources(kcd2s-game-client PRIVATE carry/carry_items.cpp carry/body_carry.cpp)
  target_link_libraries(kcd2s-game-client PRIVATE kcds::launcher)
  target_compile_definitions(kcd2s-game-client PRIVATE
    KCDS_GAME_CLIENT_VERSION="${PROJECT_VERSION}")
  if(TARGET kcds_launcher_sentry)
    target_link_libraries(kcd2s-game-client PRIVATE kcds::launcher_sentry)
    kcds_ship_crash_handler(kcd2s-game-client)
  endif()
  if(KCD2S_BUILD_TESTS)
    kcd2s_add_test(NAME runtime.resource_audio TARGET test_runtime_resource_audio
      SOURCES audio/tests/resource_audio_test.cpp audio/resource_audio.cpp audio/audio_install.cpp
              audio/voice_files.cpp
      LIBS kcd2s::integration kcd2s_runtime_minhook)
    target_compile_definitions(test_runtime_resource_audio PRIVATE NOMINMAX)
    target_include_directories(test_runtime_resource_audio PRIVATE ${KCD2S_MINHOOK_DIR}/include)
    kcd2s_add_test(NAME runtime.web_view_lifetime TARGET test_runtime_web_view_lifetime
      SOURCES ../ui/web/tests/view_lifetime_test.cpp ../ui/web/page_keyboard.cpp
      LIBS kcds::cef kcds::loader_abi d3d11 dxgi d2d1 user32 gdi32 advapi32 ole32 shell32 shlwapi)
    target_include_directories(test_runtime_web_view_lifetime PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/../ui/web")
    add_dependencies(test_runtime_web_view_lifetime kcds-web-helper)
    kcds_ship_cef(test_runtime_web_view_lifetime)
    add_custom_command(TARGET test_runtime_web_view_lifetime POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:kcds-web-helper>"
              "$<TARGET_FILE_DIR:test_runtime_web_view_lifetime>")
  endif()
endif()
