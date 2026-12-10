#ifndef ALL_TESTS_H
#define ALL_TESTS_H

// test that events are inserted into the queue in the order in which they are raised. If
// foo occurs before bar, success, otherwise failure -->
TEST(w3c, 144)
{
	sc_test144 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test144::state_pass>());
}

// test that default initial state is first in document order.  If we enter s0 first we succeed, if s1, failure.
TEST(w3c, 355)
{
	sc_test355 sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_test355::state_pass>());
}

// test that default initial states are entered when a compound state is entered.  First we test
// the 'initial' attribute, then the initial element, then default to the first child in document order.  
// If we get to s01111 we succeed, if any other state, failure.
TEST(w3c, 364)
{
	sc_test364 sc;
	sc.init();
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_test364::state_pass>());
}

// test that entering a final state generates done.state.parentid after executing the onentry elements.  
// Var1 should be set to 2 (but not 3) by the time the event is raised
TEST(w3c, 372)
{
	sc_test372 sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_test372::state_pass>());
}

// test that onentry handlers are executed in document order.  event1 should be raised before event2
TEST(w3c, 375)
{
	sc_test375 sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_test375::state_pass>());
}

// test that each onentry handler is a separate block.The <send> of event1 will cause an error but
// the increment to var1 should happen anyways
// todo: must support <send> for this test to work
// todo: supporting <send> correctly requires implementing an event I/O processor
TEST(w3c, 376)
{
	sc_test376 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test376::state_pass>());
}

// test that onexit handlers are executed in document order.  event1 should be raised before event2
TEST(w3c, 377)
{
	sc_test377 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test377::state_pass>());
}

// test that each onexithandler is a separate block. The <send> of event1 will cause an error but
// the increment to var1 should happen anyways
TEST(w3c, 378)
{
	sc_test378 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test378::state_pass>());
}

// test that executable content in the <initial> transition executes after the onentry handler on the state
// and before the onentry handler of the child states.  Event1, event2, and event3 should occur in that order.
TEST(w3c, 412)
{
	sc_test412 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test412::state_pass>());
}

// if [a transition's] 'type' is "external", its exit set consists of all active states that are proper descendents of the Least Common Compound Ancestor (LCCA) of the source and target states.
TEST(w3c, 504)
{
	sc_test504 sc;
	sc.init();
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_test504::state_pass>());
}

// Otherwise, if the transition has 'type' "internal", its source state is a compound state and all its target states are proper descendents of its source state, the target set consists of all active states that are proper descendents of its source state.
TEST(w3c, 505)
{
	sc_test505 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test505::state_pass>());
}

// If a transition has 'type' of "internal", but its source state is not a compound state or its target states are not all proper descendents of its source state, its exit set is defined as if it had 'type' of "external".
TEST(w3c, 506)
{
	sc_test506 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_test506::state_pass>());
	// todo s2 does not exit twice
}

// If a transition has 'type' of "internal", but its source state is not a compound state, its exit set is defined as if it had 'type' of "external".
TEST(w3c, 533)
{
	sc_test533 sc;
	sc.init();
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_test533::state_pass>());
}

// test that we generate done.state.id when all a parallel state's children are in final states
TEST(w3c, 570)
{
	sc_test570 sc;
	sc.init();
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_test570::state_pass>());
}

// test that the 'initial' value of scxml is respected.  We set the value to deeply nested non-default parallel siblings and
// test that both are entered. 
TEST(w3c, 576)
{
	sc_test576 sc;
        sc.init();
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_test576::state_pass>());
}

TEST(event_list, event_a)
{
	sc_event_list sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_list::state_init>());
	sc.dispatch(&sc_event_list::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
}

TEST(event_list, event_b)
{
	sc_event_list sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_list::state_init>());
	sc.dispatch(&sc_event_list::state::event_b);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
}

TEST(event_list, event_c)
{
	sc_event_list sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_list::state_init>());
	sc.dispatch(&sc_event_list::state::event_c);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
}

TEST(event_list, inline_condition_and_action_for_each_event)
{
	for (auto event : {&sc_event_list::state::event_start, &sc_event_list::state::event_resume}) {
		sc_event_list sc;
		sc.init();
		sc.dispatch(event);
		EXPECT_TRUE(sc.model.In<sc_event_list::state_init>());
		EXPECT_EQ(0, sc.model.count);

		sc.model.choice = 1;
		sc.dispatch(event);
		EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
		EXPECT_EQ(1, sc.model.count);
	}
}

TEST(event_list, distinct_inline_transitions_with_same_event_and_target)
{
	for (int choice : {1, 2}) {
		sc_event_list sc;
		sc.model.choice = choice;
		sc.init();
		sc.dispatch(&sc_event_list::state::event_choose);
		EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
		EXPECT_EQ(choice, sc.model.count);
	}
}

template<> void sc_event_list::transition_actions<&sc_event_list::state::event_fallback,
                                                 sc_event_list::state_init, sc_event_list::state_pass>::enter(sc_event_list::data_model &m)
{
	m.count = 5;
}

TEST(event_list, collision_falls_back_to_custom_action_when_inline_action_is_absent)
{
	for (int choice : {0, 1}) {
		sc_event_list sc;
		sc.model.choice = choice;
		sc.init();
		sc.dispatch(&sc_event_list::state::event_fallback);
		EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
		EXPECT_EQ(choice == 1 ? 3 : 5, sc.model.count);
	}
}

template<> void sc_event_list::transition_actions<&sc_event_list::state::event_single,
                                                 sc_event_list::state_init, sc_event_list::state_pass>::enter(sc_event_list::data_model &m)
{
	m.count = 6;
}

TEST(event_list, direct_inline_guard_and_custom_action)
{
	sc_event_list sc;
	sc.init();
	sc.dispatch(&sc_event_list::state::event_single);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_init>());
	sc.model.choice = 1;
	sc.dispatch(&sc_event_list::state::event_single);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
	EXPECT_EQ(6, sc.model.count);
}

TEST(event_list, direct_eventless_guard_and_action)
{
	sc_event_list sc;
	sc.model.choice = 1;
	sc.init();
	sc.dispatch(&sc_event_list::state::event_check_eventless);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
	EXPECT_EQ(4, sc.model.count);
}

TEST(event_list, targetless_action_with_repeated_event_descriptor)
{
	sc_event_list sc;
	sc.init();
	sc.dispatch(&sc_event_list::state::event_a);
	sc.dispatch(&sc_event_list::state::event_tock);
	EXPECT_EQ(1, sc.model.attempts);
	EXPECT_EQ(0, sc.model.count);
	sc.dispatch(&sc_event_list::state::event_tick);
	EXPECT_EQ(2, sc.model.attempts);
	EXPECT_EQ(1, sc.model.count);
	EXPECT_TRUE(sc.model.In<sc_event_list::state_pass>());
}

// test transitions through state a -> b -> c
TEST(event_tokens, 0)
{
        sc_event_tokens sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_init>());
        sc.dispatch(&sc_event_tokens::state::event_but_a);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_a>());
        sc.dispatch(&sc_event_tokens::state::event_but_b);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_b>());
        sc.dispatch(&sc_event_tokens::state::event_but_c);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_c>());
}

TEST(event_tokens, 1)
{
        sc_event_tokens sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_init>());
        sc.dispatch(&sc_event_tokens::state::event_but_a);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_a>());
        sc.dispatch(&sc_event_tokens::state::event_but);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_but>());
}

TEST(event_tokens, 2)
{
        sc_event_tokens sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_init>());
        sc.dispatch(&sc_event_tokens::state::event_but_a);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_a>());
        sc.dispatch(&sc_event_tokens::state::event_but_c);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_but>());
}

TEST(event_tokens, 3)
{
        sc_event_tokens sc;
        sc.init();
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_init>());
        sc.dispatch(&sc_event_tokens::state::event_but_a);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_a>());
        sc.dispatch(&sc_event_tokens::state::event_dummy0);
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_default>());
}

#ifdef SCXMLCC_TEST_STRING_EVENTS
TEST(event_tokens, unlisted_string_matches_wildcard)
{
	sc_event_tokens sc;
	sc.init();
	sc.dispatch("unlisted.example");
	EXPECT_TRUE(sc.model.In<sc_event_tokens::state_default>());
}
#endif

struct sc_conditional::user_model
{
	bool e0, e1, e2;
	user_model() : e0(false), e1(false), e2(false) {}
};

template<> bool sc_conditional::transition_actions<&sc_conditional::state::event_a, sc_conditional::state_cluster, sc_conditional::state_end0>::condition(sc_conditional::data_model &m)
{
	return m.user->e0;
}

template<> bool sc_conditional::transition_actions<&sc_conditional::state::event_a, sc_conditional::state_ok0, sc_conditional::state_end1>::condition(sc_conditional::data_model &m)
{
	return m.user->e1;
}

template<> bool sc_conditional::transition_actions<&sc_conditional::state::event_a, sc_conditional::state_ok0, sc_conditional::state_end2>::condition(sc_conditional::data_model &m)
{
	return m.user->e2;
}

TEST(conditional, 0)
{
	sc_conditional::user_model m;
	sc_conditional sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
	sc.dispatch(&sc_conditional::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
}

TEST(conditional, 1)
{
	sc_conditional::user_model m;
	sc_conditional sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
	sc.model.user->e0 = true;
	sc.dispatch(&sc_conditional::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_conditional::state_end0>());
}

TEST(conditional, 2)
{
	sc_conditional::user_model m;
	sc_conditional sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
	sc.model.user->e1 = true;
	sc.dispatch(&sc_conditional::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_conditional::state_end1>());
}

TEST(conditional, 3)
{
	sc_conditional::user_model m;
	sc_conditional sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
	sc.model.user->e2 = true;
	sc.dispatch(&sc_conditional::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_conditional::state_end2>());
}

TEST(conditional, 4)
{
	sc_conditional::user_model m;
	sc_conditional sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
	sc.model.user->e0 = true;
	sc.model.user->e1 = true;
	sc.model.user->e2 = true;
	sc.dispatch(&sc_conditional::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_conditional::state_end1>());
}

TEST(conditional, 5)
{
	sc_conditional::user_model m;
	sc_conditional sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_conditional::state_ok0>());
	sc.model.user->e0 = true;
	sc.model.user->e2 = true;
	sc.dispatch(&sc_conditional::state::event_a);
	EXPECT_TRUE(sc.model.In<sc_conditional::state_end2>());
}

struct sc_timer_switch::user_model 
{
	int timer;
};

template<> void sc_timer_switch::state_actions<sc_timer_switch::state_off>::enter(sc_timer_switch::data_model &m)
{
	m.user->timer = 0;
}

template<> bool sc_timer_switch::transition_actions<&sc_timer_switch::state::unconditional, sc_timer_switch::state_on, sc_timer_switch::state_off>::condition(sc_timer_switch::data_model &m)
{
	return m.user->timer >= 5;
}

template<> void sc_timer_switch::transition_actions<&sc_timer_switch::state::event_timer, sc_timer_switch::state_on>::enter(sc_timer_switch::data_model &m)
{
	++m.user->timer;
}

TEST(timer_switch, 0)
{
	sc_timer_switch::user_model m;
	sc_timer_switch sc(&m);
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_off>());
	sc.dispatch(&sc_timer_switch::state::event_button);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_on>());
	sc.dispatch(&sc_timer_switch::state::event_button);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_off>());
	sc.dispatch(&sc_timer_switch::state::event_button);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_on>());
	sc.dispatch(&sc_timer_switch::state::event_timer);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_on>());
	sc.dispatch(&sc_timer_switch::state::event_timer);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_on>());
	sc.dispatch(&sc_timer_switch::state::event_timer);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_on>());
	sc.dispatch(&sc_timer_switch::state::event_timer);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_on>());
	sc.dispatch(&sc_timer_switch::state::event_timer);
	EXPECT_TRUE(sc.model.In<sc_timer_switch::state_off>());
}

// todo count enter/exit's
TEST(lcca_parallel, 0)
{
	sc_lcca_parallel sc;
	sc.init();
	EXPECT_EQ(3, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_A1>());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_B1>());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_C1>());
	sc.dispatch(&sc_lcca_parallel::state::event_e0);
	EXPECT_EQ(3, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_A1>());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_B1>());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_C2>());
	sc.dispatch(&sc_lcca_parallel::state::event_e1);
	EXPECT_EQ(3, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_A1>());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_B2>());
	EXPECT_TRUE(sc.model.In<sc_lcca_parallel::state_C1>());
}

// This sc could not build because of a missing event in state
// Just test that this builds and can be instantiated.
TEST(issue_69, 0)
{
	sc_issue_69 sc;
	sc.init();
}

// This sc could not build because of a missing event in state, when raising event with no matching transition
// Just test that this builds and can be instantiated.
TEST(issue_72, 0)
{
	sc_issue_72 sc;
	sc.init();
}

// This sc could not build because of a wrong generated script
// Just test that this builds and can be instantiated.
TEST(issue_88, 0)
{
	sc_issue_88 sc;
	sc.init();
}

// issue: state_P1S1 is exited when initial transitions is taken.
TEST(issue_94, 0)
{
	sc_issue_94 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_issue_94::state_P1S1>());
	EXPECT_TRUE(sc.model.In<sc_issue_94::state_P1P1S1>());
	EXPECT_TRUE(sc.model.In<sc_issue_94::state_P1P1S2>());
}

// issue: wrong transition taken
TEST(issue_97, 0)
{
	sc_issue_97 sc;
	sc.init();
	EXPECT_TRUE(sc.model.In<sc_issue_97::state_P1S1S1>());
	EXPECT_TRUE(sc.model.In<sc_issue_97::state_P1S2S1>());
	sc.dispatch(&sc_issue_97::state::event_ev1);
	EXPECT_TRUE(sc.model.In<sc_issue_97::state_P1S1S2>());
	EXPECT_TRUE(sc.model.In<sc_issue_97::state_P1S2S1>());
}

TEST(eventless, 0)
{
	sc_eventless sc;
	sc.init();
	// send event without matching transition, eventless transition must be executed
	sc.model.cont = true; // is reset by transition script
	sc.dispatch(&sc_eventless::state::event_ev1);
	EXPECT_TRUE(sc.model.In<sc_eventless::state_State_2>());

	// Send trigger for eventless transitions
	sc.model.cont = true; // is reset by transition script
	sc.dispatch(); // use default param for eventless transition
	EXPECT_TRUE(sc.model.In<sc_eventless::state_State_3>());
}

// Exit parallel state with transition which source is parent of that parallel state
TEST(parallel_exit, 0)
{
	sc_parallel_exit sc;
	sc.init();
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateA>());
	sc.dispatch(&sc_parallel_exit::state::event_event1);
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateB1>());
	sc.dispatch(&sc_parallel_exit::state::event_event2);
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateB2>());
	sc.dispatch(&sc_parallel_exit::state::event_event3);
	EXPECT_EQ(2, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateP11>());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateP21>());
	sc.dispatch(&sc_parallel_exit::state::event_event4);
	EXPECT_EQ(2, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateP12>());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateP21>());
	sc.dispatch(&sc_parallel_exit::state::event_event5);
	EXPECT_EQ(2, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateP12>());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateP22>());
	sc.dispatch(&sc_parallel_exit::state::event_event6);
	EXPECT_EQ(1, sc.model.cur_state.size());
	EXPECT_TRUE(sc.model.In<sc_parallel_exit::state_stateA>());
}

TEST(select_once, inherited_targetless_candidate_runs_once)
{
	sc_select_once sc;
	sc.init();
	for (int count = 1; count <= 2; ++count) {
		sc.dispatch(&sc_select_once::state::event_once);
		EXPECT_EQ(count, sc.model.once_guard_evaluations);
		EXPECT_EQ(count, sc.model.once_actions);
	}

	EXPECT_TRUE(sc.model.In<sc_select_once::state_left1>());
	EXPECT_TRUE(sc.model.In<sc_select_once::state_right1>());
	EXPECT_EQ(4, sc.model.cur_state.size());
}

TEST(select_once, targetless_candidate_coexists_with_independent_region_transition)
{
	sc_select_once sc;
	sc.init();
	sc.dispatch(&sc_select_once::state::event_mix);

	EXPECT_EQ(1, sc.model.mix_guard_evaluations);
	EXPECT_EQ(1, sc.model.mix_actions);
	EXPECT_EQ(1, sc.model.region_mix_actions);
	EXPECT_TRUE(sc.model.In<sc_select_once::state_left2>());
	EXPECT_TRUE(sc.model.In<sc_select_once::state_right1>());
	EXPECT_EQ(4, sc.model.cur_state.size());
}

TEST(select_once, descendant_candidate_wins_over_overlapping_ancestor)
{
	sc_select_once sc;
	sc.init();
	sc.dispatch(&sc_select_once::state::event_conflict);

	EXPECT_TRUE(sc.model.In<sc_select_once::state_left1>());
	EXPECT_TRUE(sc.model.In<sc_select_once::state_right2>());
	EXPECT_FALSE(sc.model.In<sc_select_once::state_done>());
	EXPECT_EQ(1, sc.model.region_conflict_actions);
	EXPECT_EQ(0, sc.model.ancestor_conflict_actions);
}

TEST(select_once, same_signature_transitions_keep_distinct_inline_bodies)
{
	sc_select_once sc;
	sc.init();
	sc.dispatch(&sc_select_once::state::event_duplicate);

	EXPECT_TRUE(sc.model.In<sc_select_once::state_done>());
	EXPECT_EQ(1, sc.model.duplicate_guard_evaluations);
	EXPECT_EQ(0, sc.model.first_duplicate_actions);
	EXPECT_EQ(1, sc.model.second_duplicate_actions);
	EXPECT_EQ(112, sc.model.nested_exit_order); // Both leaves, then their parent once.
	EXPECT_EQ(1, sc.model.cur_state.size());
}

#endif
