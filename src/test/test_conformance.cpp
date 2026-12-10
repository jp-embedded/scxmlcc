#include "parallel_action_order.h"
#include "cross_region_internal_external.h"

#include <gtest/gtest.h>

#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

class scoped_clog_capture
{
public:
	explicit scoped_clog_capture() : original_(std::clog.rdbuf(output_.rdbuf())) {}

	~scoped_clog_capture()
	{
		std::clog.rdbuf(original_);
	}

	std::vector<std::string> labels() const
	{
		std::vector<std::string> result;
		std::istringstream lines(output_.str());
		for (std::string line; std::getline(lines, line);) {
			const auto begin = line.find('[');
			const auto end = line.find(']', begin);
			if (begin != std::string::npos && end != std::string::npos)
				result.push_back(line.substr(begin + 1, end - begin - 1));
			else
				result.push_back(line);
		}
		return result;
	}

private:
	std::ostringstream output_;
	std::streambuf *original_;
};

template<class Action>
std::vector<std::string> capture_logs(Action action)
{
	scoped_clog_capture capture;
	action();
	return capture.labels();
}

std::set<std::string> active_states(sc_parallel_action_order &machine)
{
	std::set<std::string> states;
	if (machine.model.In<sc_parallel_action_order::state_running>()) states.insert("running");
	if (machine.model.In<sc_parallel_action_order::state_regions>()) states.insert("regions");
	if (machine.model.In<sc_parallel_action_order::state_left_region>()) states.insert("left_region");
	if (machine.model.In<sc_parallel_action_order::state_left_compound>()) states.insert("left_compound");
	if (machine.model.In<sc_parallel_action_order::state_left_old>()) states.insert("left_old");
	if (machine.model.In<sc_parallel_action_order::state_left_next>()) states.insert("left_next");
	if (machine.model.In<sc_parallel_action_order::state_right_region>()) states.insert("right_region");
	if (machine.model.In<sc_parallel_action_order::state_right_compound>()) states.insert("right_compound");
	if (machine.model.In<sc_parallel_action_order::state_right_old>()) states.insert("right_old");
	if (machine.model.In<sc_parallel_action_order::state_right_next>()) states.insert("right_next");
	if (machine.model.In<sc_parallel_action_order::state_right_target>()) states.insert("right_target");
	if (machine.model.In<sc_parallel_action_order::state_right_target_nested>()) states.insert("right_target_nested");
	if (machine.model.In<sc_parallel_action_order::state_right_target_default>()) states.insert("right_target_default");
	return states;
}

std::set<std::string> active_states(sc_cross_region_internal_external &machine)
{
	std::set<std::string> states;
	if (machine.model.In<sc_cross_region_internal_external::state_outer>()) states.insert("outer");
	if (machine.model.In<sc_cross_region_internal_external::state_regions>()) states.insert("regions");
	if (machine.model.In<sc_cross_region_internal_external::state_region_a>()) states.insert("region_a");
	if (machine.model.In<sc_cross_region_internal_external::state_a1>()) states.insert("a1");
	if (machine.model.In<sc_cross_region_internal_external::state_a2>()) states.insert("a2");
	if (machine.model.In<sc_cross_region_internal_external::state_region_b>()) states.insert("region_b");
	if (machine.model.In<sc_cross_region_internal_external::state_b1>()) states.insert("b1");
	if (machine.model.In<sc_cross_region_internal_external::state_b2>()) states.insert("b2");
	if (machine.model.In<sc_cross_region_internal_external::state_finished>()) states.insert("finished");
	return states;
}

} // namespace

TEST(scxml_conformance, parallel_actions_run_in_global_microstep_order)
{
	sc_parallel_action_order machine;
	const auto init_logs = capture_logs([&] { machine.init(); });
	EXPECT_EQ((std::vector<std::string>{
		"left_compound_entry", "left_old_entry", "right_compound_entry", "right_old_entry"
	}), init_logs);
	EXPECT_EQ((std::set<std::string>{
		"running", "regions", "left_region", "left_compound", "left_old",
		"right_region", "right_compound", "right_old"
	}), active_states(machine));

	const auto tick_logs = capture_logs([&] {
		machine.dispatch(&sc_parallel_action_order::state::event_tick);
	});
	EXPECT_EQ((std::vector<std::string>{
		"right_old_exit", "left_old_exit",
		"left_transition", "right_transition",
		"left_next_entry", "right_next_entry"
	}), tick_logs);
	EXPECT_EQ((std::set<std::string>{
		"running", "regions", "left_region", "left_compound", "left_next",
		"right_region", "right_compound", "right_next"
	}), active_states(machine));

	const auto reset_logs = capture_logs([&] {
		machine.dispatch(&sc_parallel_action_order::state::event_reset);
	});
	EXPECT_EQ((std::vector<std::string>{
		"right_next_exit", "left_next_exit",
		"left_reset_transition", "right_reset_transition",
		"left_old_entry", "right_old_entry"
	}), reset_logs);
	EXPECT_EQ((std::set<std::string>{
		"running", "regions", "left_region", "left_compound", "left_old",
		"right_region", "right_compound", "right_old"
	}), active_states(machine));
}

TEST(scxml_conformance, parallel_mixed_transitions_share_entry_planning)
{
	sc_parallel_action_order machine;
	capture_logs([&] { machine.init(); });

	const auto logs = capture_logs([&] {
		machine.dispatch(&sc_parallel_action_order::state::event_mixed);
	});
	EXPECT_EQ((std::vector<std::string>{
		"right_old_exit", "right_compound_exit", "left_old_exit",
		"left_mixed_transition", "right_mixed_transition",
		"left_next_entry", "right_target_entry", "right_target_nested_entry", "right_target_default_entry"
	}), logs);
	EXPECT_EQ((std::set<std::string>{
		"running", "regions", "left_region", "left_compound", "left_next",
		"right_region", "right_target", "right_target_nested", "right_target_default"
	}), active_states(machine));
}

TEST(scxml_conformance, internal_transition_reenters_all_parallel_descendants_without_exiting_source)
{
	sc_cross_region_internal_external machine;
	const auto init_logs = capture_logs([&] { machine.init(); });
	EXPECT_EQ((std::vector<std::string>{
		"outer_entry", "regions_entry", "region_a_entry", "a1_entry", "region_b_entry", "b1_entry"
	}), init_logs);
	EXPECT_EQ((std::set<std::string>{"outer", "regions", "region_a", "a1", "region_b", "b1"}),
		active_states(machine));

	const auto transition_logs = capture_logs([&] {
		EXPECT_NO_THROW(machine.dispatch(&sc_cross_region_internal_external::state::event_internal_a2));
	});
	EXPECT_EQ((std::vector<std::string>{
		"b1_exit", "region_b_exit", "a1_exit", "region_a_exit", "regions_exit",
		"internal_to_a2",
		"regions_entry", "region_a_entry", "a2_entry", "region_b_entry", "b1_entry"
	}), transition_logs);
	EXPECT_EQ((std::set<std::string>{"outer", "regions", "region_a", "a2", "region_b", "b1"}),
		active_states(machine));
}

TEST(scxml_conformance, external_transition_exits_and_reenters_source_and_parallel_descendants)
{
	sc_cross_region_internal_external machine;
	const auto init_logs = capture_logs([&] { machine.init(); });
	EXPECT_EQ((std::vector<std::string>{
		"outer_entry", "regions_entry", "region_a_entry", "a1_entry", "region_b_entry", "b1_entry"
	}), init_logs);
	EXPECT_EQ((std::set<std::string>{"outer", "regions", "region_a", "a1", "region_b", "b1"}),
		active_states(machine));

	const auto transition_logs = capture_logs([&] {
		machine.dispatch(&sc_cross_region_internal_external::state::event_external_a2);
	});
	EXPECT_EQ((std::vector<std::string>{
		"b1_exit", "region_b_exit", "a1_exit", "region_a_exit", "regions_exit", "outer_exit",
		"external_to_a2",
		"outer_entry", "regions_entry", "region_a_entry", "a2_entry", "region_b_entry", "b1_entry"
	}), transition_logs);
	EXPECT_EQ((std::set<std::string>{"outer", "regions", "region_a", "a2", "region_b", "b1"}),
		active_states(machine));
}

TEST(scxml_conformance, multiple_targets_enter_in_document_order_not_target_order)
{
	sc_cross_region_internal_external machine;
	capture_logs([&] { machine.init(); });
	const auto logs = capture_logs([&] {
		machine.dispatch(&sc_cross_region_internal_external::state::event_both);
	});
	EXPECT_EQ((std::vector<std::string>{
		"b1_exit", "region_b_exit", "a1_exit", "region_a_exit", "regions_exit",
		"internal_to_both",
		"regions_entry", "region_a_entry", "a2_entry", "region_b_entry", "b2_entry"
	}), logs);
	EXPECT_EQ((std::set<std::string>{"outer", "regions", "region_a", "a2", "region_b", "b2"}),
		active_states(machine));
}

TEST(scxml_conformance, top_level_final_exits_the_session_and_stops_dispatching)
{
	sc_cross_region_internal_external machine;
	capture_logs([&] { machine.init(); });
	const auto logs = capture_logs([&] {
		machine.dispatch(&sc_cross_region_internal_external::state::event_stop);
	});
	EXPECT_EQ((std::vector<std::string>{
		"b1_exit", "region_b_exit", "a1_exit", "region_a_exit", "regions_exit", "outer_exit",
		"finished_entry", "finished_exit"
	}), logs);
	EXPECT_TRUE(machine.model.finished);
	EXPECT_TRUE(active_states(machine).empty());
	EXPECT_TRUE(capture_logs([&] {
		machine.dispatch(&sc_cross_region_internal_external::state::event_internal_a2);
	}).empty());
}
