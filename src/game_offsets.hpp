#pragma once

// Game image and memory layout for GTA VI 1.0.2.1 (x64).
// Image addresses are RVAs. Structure offsets and strides are in bytes.
namespace game_offsets {

namespace image {
inline constexpr auto coff_timestamp = 0x6af783d4;
inline constexpr auto min_size = 184995840;
inline constexpr auto max_size = 1ull << 30;
inline constexpr char build[] = "1.0.2.1";
} // namespace image

namespace audio {
inline constexpr auto node_pool = 0x9af29f8;
inline constexpr auto active_nodes = 0x9aeb630;
inline constexpr auto bank_table = 0xa9246e8;
inline constexpr auto bank_count = 0x9ab806c;
inline constexpr auto pool_base = 0;
inline constexpr auto pool_count = 8;
inline constexpr auto pool_stride = 12;
inline constexpr auto node_kinds_delta = 0xaa8;
} // namespace audio

namespace node {
inline constexpr auto source_vtable = 0x65f4e20;
inline constexpr auto grouped_vtable = 0x65f4ad0;
inline constexpr auto dsp_vtable = 0x65f4d30;
inline constexpr auto kind4_vtable = 0x65f5050;
inline constexpr auto kind5_vtable = 0x65f49e0;
inline constexpr auto vptr = 0;
inline constexpr auto buffers = 8;
inline constexpr auto control = 0x34;
inline constexpr auto kind = 0x36;
inline constexpr auto channel = 0x37;
inline constexpr auto flags = 0x38;
inline constexpr auto total_samples = 0x40;
inline constexpr auto total_samples_high = 0x44;
inline constexpr auto decoder = 0x60;
inline constexpr auto bank = 0x68;
inline constexpr auto ordinal = 0x6a;
inline constexpr auto clip = 0x70;
inline constexpr auto channels = 0x78;
inline constexpr auto sample = 0xac;
inline constexpr auto rate = 0xbc;
inline constexpr auto enabled = 0xc0;
inline constexpr auto state = 0xd0;
inline constexpr auto length = 0xd8;
inline constexpr auto field_dc = 0xdc;
inline constexpr auto data_bytes = 0xe0;
inline constexpr auto field_ec = 0xec;
inline constexpr auto group_capacity = 0x108;
inline constexpr auto group_count = 0x10c;
inline constexpr auto groups = 0x110;
inline constexpr auto codec_flags = 0x114;
inline constexpr auto decoder_flags = 0x117;
inline constexpr auto mix_tick = 0x1ec;
inline constexpr auto current_decoder = decoder - total_samples;
inline constexpr auto current_bank = bank - total_samples;
inline constexpr auto current_clip = clip - total_samples;
inline constexpr auto current_sample = sample - total_samples;
inline constexpr auto decoder_bank = bank - decoder;
inline constexpr auto decoder_clip = clip - decoder;
inline constexpr auto bank_clip = clip - bank;
inline constexpr auto current_total = 0;
inline constexpr auto decoder_at_slice = 0;
inline constexpr auto bank_at_slice = 0;
inline constexpr auto route_slice = 0x32;
inline constexpr auto route_control = control - route_slice;
inline constexpr auto route_channel = channel - route_slice;
inline constexpr auto route_flags = flags - route_slice;
inline constexpr auto snapshot_span = 0x200;
} // namespace node

namespace dsp {
inline constexpr auto routes = 0x40;
inline constexpr auto route_format = 0x48;
inline constexpr auto route_source = 0x4a;
inline constexpr auto route_count = 0x240;
inline constexpr auto field_248 = 0x248;
inline constexpr auto route_value_b = 4;
inline constexpr auto route_value_c = 8;
inline constexpr auto route_stride = 16;
inline constexpr auto route_source_in_entry = route_source - routes;
} // namespace dsp

namespace decoder {
inline constexpr auto opus_vtable = 0x65f4730;
inline constexpr auto family2_vtable = 0x65f4fc0;
inline constexpr auto family3_vtable = 0x65f4f30;
inline constexpr auto vptr = 0;
inline constexpr auto codec = 8;
inline constexpr auto field_c = 12;
inline constexpr auto opus_ring = 0x100;
inline constexpr auto other_ring = 0x10;
inline constexpr auto ring_capacity = 0xc;
inline constexpr auto ring_count = 0x34;
inline constexpr auto ring_cursor = 0x38;
inline constexpr auto read_span = 0x140;
inline constexpr auto opus_cursor = opus_ring + ring_cursor;
inline constexpr auto opus_capacity = opus_ring + ring_capacity;
inline constexpr auto opus_count = opus_ring + ring_count;
} // namespace decoder

namespace voice_group {
inline constexpr auto vptr = 0;
inline constexpr auto field_c0 = 0xc0;
inline constexpr auto count = 0xc4;
inline constexpr auto table = 0xc8;
inline constexpr auto flags = 0x1a7;
inline constexpr auto read_span = 0x1b0;
} // namespace voice_group

namespace voice {
inline constexpr auto slot_count = 0xc2;
inline constexpr auto current_slot = 0xc3;
inline constexpr auto field_c4 = 0xc4;
inline constexpr auto paused = 0xc6;
inline constexpr auto enabled = 0xc7;
inline constexpr auto initialized = 0xc8;
inline constexpr auto initial = 0xc9;
inline constexpr auto clip = 0xd0;
inline constexpr auto gain = 0xa8;
inline constexpr auto field_ac = 0xac;
inline constexpr auto field_b0 = 0xb0;
inline constexpr auto field_f4 = 0xf4;
inline constexpr auto decoder_ready = 0x113;
inline constexpr auto slot_stride = 0x30;
inline constexpr auto slot_origin = 0x18;
inline constexpr auto slot_sample = 0x1c;
inline constexpr auto slot_field_20 = 0x20;
inline constexpr auto slot_field_24 = 0x24;
inline constexpr auto slot_rate = 0x26;
inline constexpr auto slot_field_28 = 0x28;
inline constexpr auto read_span = 0x118;
} // namespace voice

namespace bank {
inline constexpr auto magic = 0;
inline constexpr auto header_field_4 = 4;
inline constexpr auto layout = 6;
inline constexpr auto stream_count = 8;
inline constexpr auto directory_bytes = 12;
inline constexpr auto stream_words = 16;
inline constexpr auto directory_refs = 0x30;
inline constexpr auto index = 0xb4;
inline constexpr auto stride = 0x868;
inline constexpr auto header_ptr = 0;
inline constexpr auto resource = 8;
} // namespace bank

namespace clip {
inline constexpr auto format_samples = 0;
inline constexpr auto format_rate = 8;
inline constexpr auto format_codec = 28;
inline constexpr auto format_channels = 29;
inline constexpr auto format = 0x30;
inline constexpr auto bank = 0x50;
inline constexpr auto ordinal = 0x52;
inline constexpr auto data_bytes = 0x5c;
} // namespace clip

namespace mixer {
inline constexpr auto global = 0xa924088;
inline constexpr auto edges = 0x9ac81c0;
inline constexpr auto edge_gains = 0x9ab81c0;
inline constexpr auto filter_masks = 0x9aea944;
inline constexpr auto vtable = 0x65f48b0;
inline constexpr auto post_process = 0x5267350;
inline constexpr auto category_count = 0xaa282ec;
inline constexpr auto category_table = 0xaa282f8;
inline constexpr auto resolved_categories = 0x9f148e8;
inline constexpr auto volume_sliders = 0x9f15e94;
inline constexpr auto send_hook = 0x4dccc10;
inline constexpr auto send_call = 0x4dcca0d;
inline constexpr auto send_mode_check = 0x4dcccc4;
inline constexpr auto send_gain_check = 0x4dce080;
inline constexpr auto scanner_pos_slot = 0xaa36930;
inline constexpr auto scanner_fe_slot = 0xaa3692e;
inline constexpr auto speech_slot = 0xaa36934;
inline constexpr auto radio_slot = 0xaa36936;
inline constexpr auto spatial_reverb_slot = 0xaa36924;
inline constexpr auto sfx_mix_slot = 0xaa36932;
inline constexpr auto filtered_bandpass_slot = 0xaa3693c;
inline constexpr auto sink = 8;
inline constexpr auto bus_count = 0x14;
inline constexpr auto outputs = 0x18;
inline constexpr auto inputs = 0x28;
inline constexpr auto input_count = 0x1540;
inline constexpr auto tick = 0x1548;
inline constexpr auto last_tick = 0x154c;
inline constexpr auto switches = 0x3cdfa;
inline constexpr auto channel_paused = 0x3ce10;
inline constexpr auto conditions = 0x3ceba;
inline constexpr auto condition_count = 0x3d3fc;
inline constexpr auto control_region = 0x1660;
inline constexpr auto controls = 0x3030;
inline constexpr auto control_stride = 0x468;
inline constexpr auto control_state = 0x460;
inline constexpr auto resolved_category_stride = 0x70;
inline constexpr auto category_gain = 0x70;
inline constexpr auto category_index = 0x10a;
inline constexpr auto category_parent = 0x108;
inline constexpr auto category_flags = 0x13c;
inline constexpr auto category_field_b8 = 0xb8;
inline constexpr auto category_field_bc = 0xbc;
inline constexpr auto resolved_category_field_48 = 0x48;
inline constexpr auto resolved_category_field_4c = 0x4c;
inline constexpr auto control_active = 0;
inline constexpr auto control_field_1 = 1;
inline constexpr auto control_paused = 2;
inline constexpr auto control_field_3 = 3;
inline constexpr auto render_vslot = 0xa8;
inline constexpr auto post_vslot = 0x80;
inline constexpr auto category_ref_pointer = 0;
inline constexpr auto category_first_parameter = 4;
inline constexpr auto category_ref_flags = 8;
inline constexpr auto category_ref_stride = 16;
inline constexpr auto category_last_parameter = 0x20;
inline constexpr auto category_first_field = 0;
inline constexpr auto resolved_category_first_field = 0;
} // namespace mixer

namespace input {
inline constexpr auto route_capacity = 0x230;
inline constexpr auto route_count = 0x234;
inline constexpr auto routes = 0x240;
inline constexpr auto state = 0x5b0;
inline constexpr auto ring = 0x5e0;
inline constexpr auto cursor = 0x5e8;
inline constexpr auto binding = 0x5f0;
inline constexpr auto buffer = 0x5f4;
inline constexpr auto node_index = 0x5f8;
inline constexpr auto lane = 0x5fa;
inline constexpr auto flags = 0x5fc;
inline constexpr auto stride = 0x600;
inline constexpr auto binding_buffer = buffer - binding;
inline constexpr auto binding_node = node_index - binding;
inline constexpr auto binding_lane = lane - binding;
inline constexpr auto binding_flags = flags - binding;
inline constexpr auto filter_mask_first = 0;
inline constexpr auto filter_mask_second = 4;
inline constexpr auto filter_mask_third = 8;
inline constexpr auto filter_type = 20;
inline constexpr auto filter_enabled = 21;
inline constexpr auto filter_stride = 24;
inline constexpr auto send_previous = 64;
inline constexpr auto send_edge = 128;
inline constexpr auto send_stride = 144;
inline constexpr auto filter_alternate = 0xa8;
} // namespace input

namespace bus {
inline constexpr auto rms = 0x90;
inline constexpr auto peak = 0x2d0;
inline constexpr auto input_edges = 0x428;
inline constexpr auto output_edges = 0x4e8;
inline constexpr auto processors = 0x508;
inline constexpr auto channel_indices = 0x628;
inline constexpr auto channel_pointers = 0x670;
inline constexpr auto field_7b0 = 0x7b0;
inline constexpr auto input_count = 0x7c8;
inline constexpr auto output_count = 0x7cc;
inline constexpr auto channels = 0x7d0;
inline constexpr auto index = 0x7d4;
inline constexpr auto contributors = 0x7dc;
inline constexpr auto status = 0x7e4;
inline constexpr auto mode = 0x7f8;
inline constexpr auto field_7fc = 0x7fc;
inline constexpr auto source_selector = 0x802;
inline constexpr auto flag_804 = 0x804;
inline constexpr auto flag_805 = 0x805;
inline constexpr auto flag_806 = 0x806;
inline constexpr auto flag_807 = 0x807;
inline constexpr auto flag_808 = 0x808;
inline constexpr auto flag_809 = 0x809;
inline constexpr auto flag_80a = 0x80a;
inline constexpr auto flag_80c = 0x80c;
inline constexpr auto name_hash = 0x810;
inline constexpr auto stride = 0x820;
inline constexpr unsigned rms_unsigned = rms;
inline constexpr unsigned peak_unsigned = peak;
inline constexpr auto info_index = index - channels;
inline constexpr auto info_hash = name_hash - channels;
inline constexpr auto info_mode = mode - channels;
inline constexpr auto info_contributors = contributors - channels;
inline constexpr auto info_status = status - channels;
inline constexpr auto info_selector = source_selector - channels;
inline constexpr auto info_idle = flag_80a - channels;
inline constexpr auto info_active = flag_806 - channels;
inline constexpr auto info_meter = flag_80c - channels;
inline constexpr auto output_index = index - channel_pointers;
inline constexpr auto output_channels = channels - channel_pointers;
inline constexpr auto output_status = status - channel_pointers;
inline constexpr auto output_mode = mode - channel_pointers;
inline constexpr auto output_hash = name_hash - channel_pointers;
inline constexpr auto target_hash = name_hash - index;
inline constexpr auto info_channels = 0;
inline constexpr auto target_index = 0;
} // namespace bus

namespace edge {
inline constexpr auto gain_index_at_tail = 0;
inline constexpr auto gain_index = 20;
inline constexpr auto field_22 = 22;
inline constexpr auto source = 24;
inline constexpr auto destination = 26;
inline constexpr auto flags = 27;
inline constexpr auto stride = 32;
inline constexpr auto gain_stride = 64;
inline constexpr auto tail_source = source - gain_index;
inline constexpr auto tail_destination = destination - gain_index;
inline constexpr auto tail_flags = flags - gain_index;
inline constexpr auto field_0 = 0;
inline constexpr auto field_4 = 4;
inline constexpr auto field_8 = 8;
inline constexpr auto field_c = 12;
} // namespace edge

namespace radio {
inline constexpr auto manager = 0xab5cdf8;
inline constexpr auto manager_vtable = 0x61da110;
inline constexpr auto station_table = 0x40;
inline constexpr auto station_count = 0x840;
inline constexpr auto station_asset = 0x360;
inline constexpr auto station_control = 8;
inline constexpr auto asset_id = 8;
inline constexpr auto station_gain = 0x638;
inline constexpr auto manager_f60 = 0xf60;
inline constexpr auto manager_f90 = 0xf90;
inline constexpr auto manager_fff = 0xfff;
inline constexpr auto manager_1000 = 0x1000;
inline constexpr auto station_634 = 0x634;
inline constexpr auto station_63c = 0x63c;
inline constexpr auto station_64e = 0x64e;
inline constexpr auto station_658 = 0x658;
inline constexpr auto receivers = 0x350;
inline constexpr auto receiver_count = 0x354;
inline constexpr auto receiver_list = 0x358;
inline constexpr auto receiver_capacity = 0;
inline constexpr auto receiver_array_count = receiver_count - receivers;
inline constexpr auto receiver_array_list = receiver_list - receivers;
} // namespace radio

namespace receiver {
inline constexpr auto getter = 0x4ea6040;
inline constexpr auto vtable = 0x61d96f0;
inline constexpr auto position_getter = 0x51d9d90;
inline constexpr auto inline_getter = 0x245cb20;
inline constexpr auto indirect_getter = 0x54d6370;
inline constexpr auto zero_getter = 0x10eef20;
inline constexpr auto vtable_position = 0x40;
inline constexpr auto transform = 0x410;
inline constexpr auto sound_a = 0x338;
inline constexpr auto sound_b = 0x340;
inline constexpr auto attached_entity = 0x3e8;
inline constexpr auto position = 0x3f0;
inline constexpr auto station = 0x1c0;
inline constexpr auto state = 0x38c;
inline constexpr auto second_handle = sound_b - sound_a;
inline constexpr auto first_handle = 0;
} // namespace receiver

namespace ped {
inline constexpr auto pool = 0xabb6918;
inline constexpr auto lookup = 0x4372d0;
inline constexpr auto position_hook = 0x4dad4b0;
inline constexpr auto position_return = 0x148193b;
inline constexpr auto position_owner_check = 0x147eb9b;
inline constexpr auto position_context_check = 0x14818a4;
inline constexpr auto position_call_check = 0x1481920;
inline constexpr auto context_owner = 0x6d8;
inline constexpr auto owner_work = 0x100;
inline constexpr auto owner_node = 0x21c;
inline constexpr auto owner_control = 0x232;
inline constexpr auto context_x = 0x10;
inline constexpr auto context_y = 0x14;
inline constexpr auto context_z = 0x18;
inline constexpr auto position = 0x70;
inline constexpr auto component_key = 0x9c;
inline constexpr auto pool_entities = 0;
inline constexpr auto pool_stride = 8;
inline constexpr auto pool_flags = 0x28;
inline constexpr auto pool_mask = 0x30;
inline constexpr auto pool_header_span = 0x34;
inline constexpr auto nearby_count = 16;
inline constexpr auto nearby_items = 40;
inline constexpr auto position_component = component_key - position;
inline constexpr auto position_origin = 0;
} // namespace ped

namespace spatial {
inline constexpr auto sound_pools = 0xab73aa0;
inline constexpr auto sound_stride = 0xab73a88;
inline constexpr auto component_tables = 0xabbeecc;
inline constexpr auto component_getter = 0x504c120;
inline constexpr auto component_storage = 0x758fc30;
inline constexpr auto party_manager = 0x9dc5c30;
inline constexpr auto sound_pool_stride = 0x8ad0;
inline constexpr auto sound_stamp_primary = 0x6208;
inline constexpr auto sound_items = 0x8ab8;
inline constexpr auto party_rows = 0x14d0;
inline constexpr auto party_stride = 0x420;
inline constexpr auto party_state = 8;
inline constexpr auto party_entities = 0x70;
inline constexpr auto party_entity_stride = 12;
inline constexpr auto component_descriptor_items = 0x90;
inline constexpr auto component_slot_object = 0x60;
inline constexpr auto component_vslot = 0x160;
inline constexpr auto component_extension = 0x130;
inline constexpr auto component_link_header = 0x18;
inline constexpr auto component_payload = 0x68;
inline constexpr auto speech_item_list = 0x10;
inline constexpr auto speech_item_count = 0x18;
inline constexpr auto speech_tag = 0x2ac;
inline constexpr auto speech_state = 0x214;
inline constexpr auto speech_preference = 0x1e4;
inline constexpr auto speech_request = 0x1c8;
inline constexpr auto speech_handle = 0x1c8;
inline constexpr auto sound_type = 0x18;
inline constexpr auto sound_voice_fields = 0x108;
inline constexpr auto sound_level = 0x6a;
inline constexpr auto sound_stamp_secondary = 0x7608;
inline constexpr auto min_sound_stride = 0x128;
inline constexpr auto min_component_stride = 0x68;
inline constexpr auto component_tables_span = 0x24;
inline constexpr auto component_link_span = 0x2f;
inline constexpr auto component_index = 9;
inline constexpr auto component_stride = 0;
inline constexpr auto component_indices = 0xc;
inline constexpr auto component_descriptor = 0x1c;
inline constexpr auto descriptor_items = 0;
inline constexpr auto descriptor_stride = 8;
inline constexpr auto link_items = 0;
inline constexpr auto link_count = 8;
inline constexpr auto link_enabled = 0x2e;
inline constexpr auto storage_items = 0;
inline constexpr auto storage_stride = 8;
inline constexpr auto storage_flags = 0x28;
inline constexpr auto storage_mask = 0x30;
inline constexpr auto sound_node_index = 0x1e;
inline constexpr auto sound_bank_ord = 0;
inline constexpr auto speech_slice_count = speech_item_count - speech_item_list;
inline constexpr auto speech_slice_items = 0;
} // namespace spatial

namespace conversation {
inline constexpr auto manager = 0xab739c0;
inline constexpr auto count = 0xb78;
inline constexpr auto slots = 0xa58;
inline constexpr auto id = 0x188;
inline constexpr auto state = 0x19c;
inline constexpr auto lines = 0x30;
inline constexpr auto current_line = 0x1e4;
} // namespace conversation

namespace subtitle {
inline constexpr auto manager = 0x0ab7eca0;
inline constexpr auto next_id = 0x06979778;
inline constexpr auto init = 0x02a91b50;
inline constexpr auto add = 0x01419460;
inline constexpr auto remove = 0x0116f130;
inline constexpr auto manager_reference = 0x0116f102;
inline constexpr auto next_id_reference = 0x0141947c;
inline constexpr auto record_check = 0x02aac54a;
inline constexpr auto category_check = 0x02aac930;
inline constexpr auto queue_check = 0x02aac84a;
inline constexpr auto header_span = 0x118;
inline constexpr auto pending_count = 0x114;
inline constexpr auto live_count = 0x5c;
inline constexpr auto group_count = 0x58;
inline constexpr auto groups = 0x60;
inline constexpr auto remove_count = 0x6c;
inline constexpr auto remove_limit = 0x68;
inline constexpr auto display_count = 0x4;
inline constexpr auto display_arrays = 0x08;
inline constexpr auto display_stride = 0x10;
inline constexpr auto pending_rows = 0x120;
inline constexpr auto group_stride = 0x710;
inline constexpr auto row_stride = 0x70;
inline constexpr auto display_length = 4;
inline constexpr auto display_ids = 8;
inline constexpr auto record_header = 16;
inline constexpr auto group_control_bytes = 16;
inline constexpr auto record_text = 16;
inline constexpr auto string_span = 16;
inline constexpr auto text_flags = 15;
inline constexpr auto text_size = 8;
inline constexpr auto text_data = 0;
inline constexpr auto text_capacity = 10;
inline constexpr auto record_mode = 0x3c;
inline constexpr auto record_flags = 0x4c;
inline constexpr auto display_check_span = 84;
inline constexpr auto pending_text = pending_rows + record_header;
} // namespace subtitle

namespace brief {
inline constexpr auto first_reference = 0x1b91caa;
inline constexpr auto second_reference = 0x44f4f02;
inline constexpr auto manager = 0x9e24dc8;
inline constexpr auto ring = 0x710;
inline constexpr auto entries = 0xdc;
inline constexpr auto entry_stride = 16;
inline constexpr auto entry_kind = 0xc;
inline constexpr auto checked_span = 0x720;
} // namespace brief

} // namespace game_offsets
