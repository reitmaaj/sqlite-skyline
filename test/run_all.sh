#!/bin/sh -eu

sh test/test_positive.sh
sh test/test_negative_data.sh
sh test/test_negative_api.sh

sh test/test_unit_parser_cases.sh
sh test/test_unit_direction_semantics.sh
sh test/test_unit_schema_contracts.sh
sh test/test_fail_empty_quoted_identifier.sh
sh test/test_fail_hidden_arg_shape.sh
sh test/test_fail_layers_validation_parity.sh
sh test/test_edge_empty_single.sh
sh test/test_edge_criteria_count_boundary.sh

sh test/test_v2_minimax_rank.sh
sh test/test_v2_leximin_rank.sh
sh test/test_v2_minimax_ties.sh
sh test/test_v2_leximin_ties.sh
sh test/test_v2_rank_domain_vs_skyline_domain.sh
sh test/test_v2_text_id_tiebreak.sh
sh test/test_v2_rank_contiguity.sh
sh test/test_v2_fail_no_criteria.sh
sh test/test_v2_fail_invalid_criterion.sh
sh test/test_v2_fail_validation_parity.sh
sh test/test_v2_fail_unknown_columns.sh
sh test/test_v2_fail_arg_types.sh

sh test/test_e2e_limit_consistency.sh
sh test/test_e2e_layers_text_ids_order.sh
sh test/test_e2e_join_shapes.sh
