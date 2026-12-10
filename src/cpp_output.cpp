/*************************************************************************
 ** Copyright (C) 2013 Jan Pedersen <jp@jp-embedded.com>
 ** 
 ** This program is free software: you can redistribute it and/or modify
 ** it under the terms of the GNU General Public License as published by
 ** the Free Software Foundation, either version 3 of the License, or
 ** (at your option) any later version.
 ** 
 ** This program is distributed in the hope that it will be useful,
 ** but WITHOUT ANY WARRANTY; without even the implied warranty of
 ** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 ** GNU General Public License for more details.
 ** 
 ** You should have received a copy of the GNU General Public License
 ** along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *************************************************************************/

#include "cpp_output.h"
#include "version.h"
#include <boost/algorithm/string.hpp>
#include <boost/smart_ptr/shared_ptr.hpp>
#include <boost/smart_ptr/make_shared.hpp>
#include <boost/algorithm/string/split.hpp>
#include <algorithm>
#include <set>
#include <iostream>
#include <stdexcept>

using namespace std;


string event_name(string event)
{
	string name = "event";
	if (event != "*") name += '_' + event;
	replace(name.begin(), name.end(), '.', '_'); // replace '.' with '_'
	return name;
}

namespace {

bool has_inline_content(const scxml_parser::transition &tr)
{
	return tr.condition || !tr.actions.empty();
}

std::string cpp_string_literal(const std::string &text)
{
	std::string result = "\"";
	for (unsigned char ch : text) {
		if (ch == '\\' || ch == '"') {
			result += '\\';
			result += ch;
		} else if (ch < 32 || ch >= 127) {
			result += '\\';
			result += char('0' + (ch >> 6));
			result += char('0' + ((ch >> 3) & 7));
			result += char('0' + (ch & 7));
		} else result += ch;
	}
	return result + '"';
}

bool is_parallel(const scxml_parser::state &s)
{
	return s.type && *s.type == "parallel";
}

bool has_eventless_transitions(const scxml_parser::state_list &states)
{
	return std::any_of(states.begin(), states.end(), [](const boost::shared_ptr<scxml_parser::state> &s) {
		return std::any_of(s->transitions.begin(), s->transitions.end(), [](const boost::shared_ptr<scxml_parser::transition> &t) {
			return t->event.empty();
		});
	});
}

bool is_state_descendant(const scxml_parser::state &s, const scxml_parser::state *parent)
{
	for (auto p = s.parent.get(); p; p = p->parent.get())
		if (p == parent) return true;
	return parent == nullptr; // The document wrapper contains every state.
}

std::vector<std::size_t> state_subtree_ends(const scxml_parser::state_list &states,
	const std::map<const scxml_parser::state *, std::size_t> &indices)
{
	std::vector<std::size_t> ends(states.size() + 1);
	for (auto i = states.rbegin(); i != states.rend(); ++i) {
		const auto id = indices.at(i->get());
		ends[id] = std::max(ends[id], id + 1);
		const auto parent = (*i)->parent ? indices.at((*i)->parent.get()) : 0;
		ends[parent] = std::max(ends[parent], ends[id]);
	}
	return ends;
}

bool event_matches(const string &descriptor, const string &event)
{
	if (descriptor == "*") return true;
	if (event.empty() || event == "*") return false;
	return event == descriptor ||
		(event.size() > descriptor.size() && event[descriptor.size()] == '.' &&
		 event.compare(0, descriptor.size(), descriptor) == 0);
}

// The source is implicit in the state. Use the same event names and effective
// destination as the generated dispatch, including targetless transitions.
std::vector<bool> transition_helpers(const scxml_parser::state &state)
{
	std::vector<bool> helpers(state.transitions.size(), false);
	std::map<std::pair<string, scxml_parser::slist>, std::set<std::size_t>> keys;
	for (std::size_t i = 0; i < state.transitions.size(); ++i) {
		const auto &tr = *state.transitions[i];
		helpers[i] = has_inline_content(tr) && tr.event.size() > 1;
		if (tr.event.empty()) keys[{"unconditional", tr.target}].insert(i);
		else for (const auto &event : tr.event) keys[{event_name(event), tr.target}].insert(i);
	}
	for (const auto &key : keys) {
		const auto &indices = key.second;
		if (indices.size() > 1 && any_of(indices.begin(), indices.end(), [&](std::size_t i) {
			return has_inline_content(*state.transitions[i]);
		})) {
			for (auto i : indices) helpers[i] = true;
		}
	}
	return helpers;
}

// At a compound state only one child is active. At a parallel state all
// regions are active. The parser lists parents before their descendants.
std::size_t parallel_capacity(const scxml_parser::state_list &states)
{
	std::map<const scxml_parser::state *, std::size_t> widths;
	for (auto i = states.rbegin(); i != states.rend(); ++i) {
		const auto *parent = (*i)->parent.get();
		const auto width = std::max(std::size_t(1), widths[i->get()]);
		auto &parent_width = widths[parent];
		if (parent && parent->type && *parent->type == "parallel") parent_width += width;
		else parent_width = std::max(parent_width, width);
	}
	return widths[nullptr];
}

std::size_t configuration_capacity(const scxml_parser::state_list &states)
{
	std::map<const scxml_parser::state *, std::size_t> sizes;
	for (auto i = states.rbegin(); i != states.rend(); ++i) {
		const auto *parent = (*i)->parent.get();
		const auto size = 1 + sizes[i->get()];
		auto &parent_size = sizes[parent];
		if (parent && is_parallel(*parent)) parent_size += size;
		else parent_size = std::max(parent_size, size);
	}
	return sizes[nullptr];
}

// Only transitions inherited by several active leaves need guard caching.
// An initial transition is selected directly by its own state, not inherited.
std::set<const scxml_parser::state *> shared_transition_sources(const scxml_parser::state_list &states)
{
	std::set<const scxml_parser::state *> shared;
	for (auto i = states.rbegin(); i != states.rend(); ++i) {
		const auto &state = **i;
		if (state.type && *state.type == "parallel") shared.insert(&state);
		if (state.parent && shared.count(&state)) shared.insert(state.parent.get());
	}
	return shared;
}

} // namespace

//todo set private/public/protected 

string cpp_output::classname()		{ return "sc_" + sc.sc().name; }
string cpp_output::state_t()		{ return "state"; }
string cpp_output::state_composite_t()	{ return "composite"; }
string cpp_output::state_final_t()	{ return "final"; }
string cpp_output::state_actions_t()	{ return "state_actions"; }

void cpp_output::gen_parallel_transition_base()
{
	out << R"cpp(	struct default_transition_content {
		template<event E, class S, class... D>
		using actions = transition_actions<E, S, D...>;
	};

	template<class Content, event E, class S, class... D>
	struct transition : Content::template actions<E, S, D...> {
		using actions = typename Content::template actions<E, S, D...>;
		static void execute(data_model &m) { transition tx; tx.actions::enter(m); }
		bool select(data_model &m, state::eval_data &eval, const state::transition_info &info)
		{
			return eval.select(info, &execute, [this, &m] { return actions::condition(m); });
		}
	};

)cpp";
}

void cpp_output::gen_transition_base()
{
	const string ret = state_t() + "*";
	const bool named_trace = opt.debug == "clog" || opt.debug == "scxmleditor";

	out << tab << "class no_state {};" << endl; 
	out << tab << "enum transition_type { external, internal };" << endl; 
	out << endl;

	std::size_t max_targets = sc.parallel_target_sizes.empty() ? 1 : *sc.parallel_target_sizes.rbegin();
	if (sc.using_parallel) {
		for (const auto &s : sc.sc().states) max_targets = std::max(max_targets, s->initial.target.size());
	}
	out << tab << "template<event E, class S";
	for(std::size_t i = 0; i < max_targets; ++i) out << ", class D" << i << " = no_state";
	out << "> class transition_actions" << endl;
	out << tab << "{" << endl;
	out << tab << tab << "protected:" << endl;
	out << tab << tab << "void enter(data_model&) {} // default enter action" << endl;
	out << tab << tab << "bool condition(data_model&) { return true; } // default condition action" << endl;
	out << tab << "};" << endl;
	out << endl;

	if (sc.using_parallel) {
		gen_parallel_transition_base();
		return;
	}

	// combined external/internal transition
	out << tab << "// external/internal transition" << endl;
	out << tab << "template<event E, class S, class D = no_state, transition_type T = external, class Actions = transition_actions<E, S, D>> class transition : public Actions" << endl;
	out << tab << "{" << endl;
	out << tab << tab << "template<transition_type I> struct id { };" << endl;
	// when exit/enter is called here without parameter, it forces the action to always exit/enter at least current state
	// for internal transitions, D must be child of S, otherwise, handle as external transition
	// S is the source state of the transition, not current state

	// transition types:
	// no	type		lca	exit action				enter action
	//------------------------------------------------------------------------------------------------------------------	
	// 0	int		src	-					enter from lca to dst (only allowed int) 1-n
	// 1	ext		src	force exit lca 1			force enter lca 1, enter from lca to dst 1-n
	// 2	int/ext		parent	exit from src to lca 1-n		enter from lca 1-n	
	// 3	int/ext		src,dst	force exit lca 1			force enter lca 1
	// 4	int/ext		dst	exit to lca 1-n, force exit lca 	force enter lca 

	// since internal use S instead S::parent_t, use composite instead S, so enter is not forced on parallel states in this case

	out << tab << tab << "void state_enter(D* d, data_model &m, id<internal>, S*) { d->template enter<composite<S, typename S::parent_t> >(m); } // internal transition, where dst is descendant of src" << endl;
	out << tab << tab << "void state_enter(D* d, data_model &m, ...) { d->template enter<typename S::parent_t>(m); } // external transition, or dst is not descendant of src" << endl;
	out << tab << tab << "void state_exit(S*, data_model &, id<internal>, S*) {} // internal transition, where dst is descendant of src" << endl;
	out << tab << tab << "void state_exit(S* s, data_model &m, ...) { s->template exit<typename D::parent_t>(m); } // external transition, or dst is not descendant of src" << endl;
	out << tab << tab << "public:" << endl;
	out << tab << tab << ret << " operator ()(S *s, " << classname() << " &sc";
	if (named_trace) out << ", const char* ename";
	out << ")" << endl << tab << tab << '{' << endl;
	out << tab << tab << tab << "if(!Actions::condition(sc.model)) return 0;" << endl;
	if(opt.debug == "clog") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"" << classname() << ": transition [\" << ename << \"] \" << S::debug_name() << \" -> \" << D::debug_name() << std::endl;" << endl;
	else if(opt.debug == "scxmlgui") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"3 \" << S::debug_name() << \" -> \" << D::debug_name() << std::endl;" << endl;
	else if(opt.debug == "scxmleditor") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"12@\" << sc.model._name << \'@\' << ename << \'@\' << std::endl;" << endl;
	out << tab << tab << tab << "D *d = sc.get_state<D>();" << endl;
	if (sc.using_compound) out << tab << tab << tab << "s->exit_to_src(sc.model, S::id());" << endl;
	out << tab << tab << tab << "state_exit(s, sc.model, id<T>(), static_cast<typename D::parent_t*>(nullptr));" << endl;
	out << tab << tab << tab << "Actions::enter(sc.model);" << endl;
	out << tab << tab << tab << "state_enter(d, sc.model, id<T>(), static_cast<typename D::parent_t*>(nullptr));" << endl;

	if(opt.debug == "scxmlgui") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"2 \" << S::debug_name() << \" -> \" << D::debug_name() << std::endl;" << endl;
	else if(opt.debug == "scxmleditor") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"13@\" << sc.model._name << \'@\' << ename << \'@\' << std::endl;" << endl;

	out << tab << tab << tab << "return d;" << endl;
	out << tab << tab << "}" << endl;
	out << tab << "};" << endl;
	out << endl;

	// transition without target
	if (sc.using_transition_no_target) {
		out << tab << "// transition with no target" << endl;
		out << tab << "template<event E, class S, class Actions> class transition<E, S, no_state, external, Actions> : public Actions" << endl;
		out << tab << "{" << endl;
		out << tab << tab << "public:" << endl;
		out << tab << tab << ret << " operator ()(S *s, " << classname() << " &sc";
		if (named_trace) out << ", const char* ename";
		out << ")" << endl << tab << tab << '{' << endl;
		out << tab << tab << tab << "if(!Actions::condition(sc.model)) return 0;" << endl;
		if(opt.debug == "clog") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"" << classname() << ": transition [\" << ename << \"] \" << S::debug_name() << std::endl;" << endl;
		else if(opt.debug == "scxmlgui") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"3 \" << S::debug_name() << \" -> \" << S::debug_name() << std::endl;" << endl;
                else if(opt.debug == "scxmleditor") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"12@\" << sc.model._name << \'@\' << ename << \'@\' << std::endl;" << endl;
		out << tab << tab << tab << "Actions::enter(sc.model);" << endl;
		if(opt.debug == "scxmlgui") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"2 \" << S::debug_name() << \" -> \" << S::debug_name() << std::endl;" << endl;
                else if(opt.debug == "scxmleditor") out << tab << tab << tab << "if (sc.model.debug) std::clog << \"13@\" << sc.model._name << \'@\' << ename << \'@\' << std::endl;" << endl;

		out << tab << tab << tab << "return s;" << endl;
		out << tab << tab << "}" << endl;
		out << tab << "};" << endl;
		out << endl;
	}

}

void cpp_output::gen_state_actions_base()
{
	out << tab << "template<class C> class " << state_actions_t() << endl;
	out << tab << "{" << endl;
	// enter/exit
	out << tab << tab << "protected:" << endl;
	out << tab << tab << "void enter(data_model&) {} // default enter action" << endl;
	out << tab << tab << "void exit(data_model&) {} // default exit action" << endl;
	out << tab << "};" << endl;
	out << endl;
}

void cpp_output::gen_state_composite_base()
{
	out << tab << "template<class C, class P> class " << state_composite_t() << " : public P, public state_actions<C>" << endl;
	out << tab << "{" << endl;

	if (sc.using_parallel) {
		out << R"cpp(		public:
		using parent_t = P;
		const state::node_info &node() const override { return C::info(); }
		bool in(const void *si) override { return si == C::id() || P::in(si); }
		void enter_self(data_model &m) override {
)cpp";
		if (opt.debug == "clog") out << "\t\t\tif (m.debug) std::clog << \"" << classname() << ": enter \" << C::debug_name() << std::endl;\n";
		else if (opt.debug == "scxmlgui") out << "\t\t\tif (m.debug) std::clog << \"1 \" << C::debug_name() << std::endl;\n";
		else if (opt.debug == "scxmleditor") out << "\t\t\tif (m.debug) std::clog << \"2@\" << m._name << '@' << C::debug_name() << '@' << std::endl;\n";
		out << "\t\t\tstate_actions<C>::enter(m);\n";
		if (opt.debug == "scxmleditor") out << "\t\t\tif (m.debug) std::clog << \"1@\" << m._name << '@' << C::debug_name() << '@' << std::endl;\n";
		out << "\t\t}\n\t\tvoid exit_self(data_model &m) override {\n";
		if (opt.debug == "clog") out << "\t\t\tif (m.debug) std::clog << \"" << classname() << ": exit \" << C::debug_name() << std::endl;\n";
		else if (opt.debug == "scxmlgui") out << "\t\t\tif (m.debug) std::clog << \"0 \" << C::debug_name() << std::endl;\n";
		else if (opt.debug == "scxmleditor") out << "\t\t\tif (m.debug) std::clog << \"4@\" << m._name << '@' << C::debug_name() << '@' << std::endl;\n";
		out << "\t\t\tstate_actions<C>::exit(m);\n";
		if (opt.debug == "scxmleditor") out << "\t\t\tif (m.debug) std::clog << \"3@\" << m._name << '@' << C::debug_name() << '@' << std::endl;\n";
		out << "\t\t}\n\t};\n\n";
		return;
	}
	out << tab << tab << "virtual " << state_t() << "* initial(" << classname() << "&) { return 0; }" << endl;

	// lca calculation
	out << tab << tab << "public:" << endl;
	out << tab << tab << "typedef P parent_t;" << endl;
	out << tab << tab << "// LCA calculation" << endl;
	out << tab << tab << "template<class T> void enter(data_model&, " << state_composite_t() << "*) {}" << endl;

	out << tab << tab << "template<class T> void enter(data_model &m, ...) { P::template enter<T>(m, static_cast<T*>(nullptr));";
	if(opt.debug == "clog") out << " if (m.debug) std::clog << \"" << classname() << ": enter \" << C::debug_name() << std::endl;";
	else if(opt.debug == "scxmlgui") out << " if (m.debug) std::clog << \"1 \" << C::debug_name() << std::endl;";
	else if(opt.debug == "scxmleditor") out << " if (m.debug) std::clog << \"2@\" << m._name << \'@\' << C::debug_name() << \'@\' << std::endl;";
	out << " state_actions<C>::enter(m);";
	if(opt.debug == "scxmleditor") out << " if (m.debug) std::clog << \"1@\" << m._name << \'@\' << C::debug_name() << \'@\' << std::endl;";
        out << " }" << endl;
	out << tab << tab << "template<class T> void exit(data_model&, " << state_composite_t() << "*) {}" << endl;

	out << tab << tab << "template<class T> void exit(data_model &m, ...) {";
	if(opt.debug == "clog") out << " if (m.debug) std::clog << \"" << classname() << ": exit \" << C::debug_name() << std::endl;";
	else if(opt.debug == "scxmlgui") out << " if (m.debug) std::clog << \"0 \" << C::debug_name() << std::endl;";
	else if(opt.debug == "scxmleditor") out << " if (m.debug) std::clog << \"4@\" << m._name << \'@\' << C::debug_name() << \'@\' << std::endl;";
	out << " state_actions<C>::exit(m); P::template exit<T>(m, static_cast<T*>(nullptr));";
	if(opt.debug == "scxmleditor") out << " if (m.debug) std::clog << \"3@\" << m._name << \'@\' << C::debug_name() << \'@\' << std::endl;";
        out << " }" << endl;

	if(sc.using_compound) {
		out << tab << tab << "virtual void exit_to_src(data_model &m, const void *sti) { if (C::id() == sti) return;";
		if(opt.debug == "clog") out << " if (m.debug) std::clog << \"" << classname() << ": exit \" << C::debug_name() << std::endl;";
		else if(opt.debug == "scxmlgui") out << " if (m.debug) std::clog << \"0 \" << C::debug_name() << std::endl;";
                else if(opt.debug == "scxmleditor") out << " if (m.debug) std::clog << \"4@\" << m._name << \'@\' << C::debug_name() << \'@\' << std::endl;";
		out << " state_actions<C>::exit(m); P::exit_to_src(m, sti);";
                if(opt.debug == "scxmleditor") out << " if (m.debug) std::clog << \"3@\" << m._name << \'@\' << C::debug_name() << \'@\' << std::endl;";
                out << " }" << endl;
	}
	out << tab << tab << "static const void* id() { static const struct{} _id; return &_id; }" << endl;
	out << tab << tab << "bool in(const void *si) { return (si == id() || P::in(si)); }" << endl;

	out << tab << "};" << endl;
	out << endl;
}

void cpp_output::gen_state_final_base()
{
	if (!sc.using_final || sc.using_parallel) return;

	out << tab << "template<class C, class P> class " << state_final_t() << " : public " << state_composite_t() << "<C, P>" << endl;
	out << tab << '{' << endl;

	out << tab << "};" << endl << endl;
}

void cpp_output::gen_model_decl()
{
	out << tab << "struct data_model;" << endl;
	out << tab << "struct user_model;" << endl;
	out << endl;
}

void cpp_output::gen_model_base_data()
{
	typedef vector<pair<string, string> > pair_vect;
	pair_vect constructs;
	using namespace boost::algorithm;
	const scxml_parser::data_list &datamodel = sc.sc().datamodel;

	constructs.push_back(make_pair("user", "um"));
	if(!opt.bare_metal) {

        if(!opt.cpp14) {
           constructs.push_back(make_pair("event_queue_int", "allocator"));
           constructs.push_back(make_pair("event_queue_ext", "allocator"));
        }

		out << tab << tab << "const std::string _sessionid;" << endl;
		constructs.push_back(make_pair("_sessionid", "std::to_string(reinterpret_cast<long long unsigned int>(this))"));
		out << tab << tab << "const std::string _name;" << endl;
		constructs.push_back(make_pair("_name", "\"" + sc.sc().name + "\""));
		if(opt.string_events) {
			// _event
			out << tab << tab << "struct EventStruct {" << endl;
			out << tab << tab << tab << "std::string name;" << endl;
			out << tab << tab << tab << any_ns << "any data;" << endl;
			out << tab << tab << tab << "void clear () { name.clear(); data = " << any_ns << "any(); };" << endl;
			out << tab << tab << "} _event;" << endl;
		}
	}
	for (scxml_parser::data_list::const_iterator i_data = datamodel.begin(); i_data != datamodel.end(); ++i_data) {
		string id = i_data->get()->id;
		const boost::optional<string> expr_opt = i_data->get()->expr;

		string type = "int"; // default type
                const auto sep = id.find_first_of(" ");
                if (sep != string::npos) {
                   // use first item as type
                   type = id.substr(0, sep);
                   id = id.substr(sep + 1);
                }
		out << tab << tab << type << ' ' << id << ';' << endl;
		if (expr_opt) {
			constructs.push_back(make_pair(id, *expr_opt));
		}
	}
        if(opt.cpp14 || opt.bare_metal) out << tab << tab << "data_model(user_model* um)" << endl;
        else out << tab << tab << "data_model(user_model* um, std::pmr::memory_resource* allocator)" << endl;
	char delim(':');

	for (pair_vect::const_iterator i_construct = constructs.begin(); i_construct != constructs.end(); ++i_construct) {
		out << tab << tab << delim << ' ' << i_construct->first << '(' << i_construct->second << ")" << endl;
		delim = ',';
	}	
	out << tab << tab << "{}" << endl;
}

std::set<std::string> cpp_output::get_event_names() const
{
	// collect events
	using namespace boost::algorithm;

	const scxml_parser::state_list &states = sc.sc().states;
	std::vector<string> events;

	for (scxml_parser::state_list::const_iterator i_state = states.begin(); i_state != states.end(); ++i_state) {

		// Final state events
		if (i_state->get()->type && *i_state->get()->type == "final") {
			if (!i_state->get()->parent) continue;
			string event = "done.state." + i_state->get()->parent->id;
			events.push_back(event);
		}

		// If parallel have a final child, the parallel state must have a done event also
		if (sc.using_final && sc.using_parallel && i_state->get()->type && *i_state->get()->type == "parallel") {
			string event = "done.state." + i_state->get()->id;
			events.push_back(event);
		}

		// Transition events
		for (scxml_parser::transition_list::const_iterator i_trans = i_state->get()->transitions.begin(); i_trans != i_state->get()->transitions.end(); ++i_trans) {
			for(scxml_parser::slist::const_iterator i_event = i_trans->get()->event.begin(); i_event != i_trans->get()->event.end(); ++i_event) {
				events.push_back(*i_event);
			}
		}

		// Raise events
		scxml_parser::plist<scxml_parser::action> actions;
		copy(i_state->get()->entry_actions.begin(), i_state->get()->entry_actions.end(), back_inserter(actions));
		copy(i_state->get()->exit_actions.begin(), i_state->get()->exit_actions.end(), back_inserter(actions));
		copy(i_state->get()->initial.actions.begin(), i_state->get()->initial.actions.end(), back_inserter(actions));
		for (scxml_parser::transition_list::const_iterator i_trans = i_state->get()->transitions.begin(); i_trans != i_state->get()->transitions.end(); ++i_trans) {
			copy(i_trans->get()->actions.begin(), i_trans->get()->actions.end(), back_inserter(actions));
		}
		for (scxml_parser::plist<scxml_parser::action>::const_iterator i = actions.begin(); i != actions.end(); ++i) {
			scxml_parser::action &a = *i->get();
			if (a.type == "raise" && ! opt.bare_metal) {
				events.push_back(a.attr["event"]);
			}
		}

	}

	// pass through set, to filter out duplicates
	set<string> event_set;
	for (vector<string>::const_iterator i_event = events.begin(); i_event != events.end(); ++ i_event) {
		// loop through event tokens
		scxml_parser::slist tokens;
		split(tokens, *i_event, is_any_of("."), token_compress_on);
		string event;
		for (scxml_parser::slist::const_iterator i_token = tokens.begin(); i_token != tokens.end(); ++i_token) {
			if (event.size()) event += '.';
			event += *i_token;
			event_set.insert(event);
		}
	}
	return event_set;
}

void cpp_output::gen_model_base()
{
	out << tab << "struct data_model" << endl;
	out << tab << "{" << endl;
	out << tab << tab << "user_model *user;" << endl;
	if (!opt.bare_metal) {
                if (opt.cpp14) {
                      out << tab << tab << "std::deque<event> event_queue_int;" << endl;
                      out << tab << tab << "std::deque<event> event_queue_ext;" << endl;
                }
                else {
                      out << tab << tab << "std::pmr::deque<event> event_queue_int;" << endl;
                      out << tab << tab << "std::pmr::deque<event> event_queue_ext;" << endl;
                }
        }
	if(sc.using_parallel) {
		out << R"cpp(		state::state_list cur_state;
		std::bitset<state::node_count> configuration;
		bool finished = false;
		template<class S> bool In() const { return configuration[S::info().index]; }
)cpp";
	}
	else {
		out << tab << tab << state_t() << " *cur_state;" << endl;
		out << tab << tab << "template <class S> bool In() { return cur_state->in(S::id()); }" << endl;
	}
	if (opt.debug == "clog" || opt.debug == "scxmlgui" || opt.debug == "scxmleditor") out << tab << tab << "bool debug = true;" << endl;
	gen_model_base_data();
	if (opt.thread_safe) {
		if (sc.using_parallel) out << R"cpp(		void push_internal_event(event e)
		{
			std::lock_guard<std::mutex> lock(queue_mutex);
			event_queue_int.emplace_back(e);
		}
)cpp";
		out << tab << tab << "void push_event(event&& e)" << endl;
		out << tab << tab << "{" << endl;
		out << tab << tab << tab << "std::unique_lock<std::mutex> lock(queue_mutex);" << endl;
		out << tab << tab << tab << "event_queue_ext.emplace_back(std::move(e));" << endl;
		out << tab << tab << tab << "lock.unlock();" << endl;
		out << tab << tab << tab << "cv.notify_one();" << endl;
		out << tab << tab << "}" << endl;
		out << tab << tab << "void push_event_front(event&& e)" << endl;
		out << tab << tab << "{" << endl;
		out << tab << tab << tab << "std::unique_lock<std::mutex> lock(queue_mutex);" << endl;
		out << tab << tab << tab << "event_queue_ext.emplace_front(std::move(e));" << endl;
		out << tab << tab << tab << "lock.unlock();" << endl;
		out << tab << tab << tab << "cv.notify_one();" << endl;
		out << tab << tab << "}" << endl;
		out << tab << tab << optional_ns << "optional<event> pop_event()" << endl;
		out << tab << tab << "{" << endl;
		out << tab << tab << tab << "std::lock_guard<std::mutex> lock(queue_mutex);" << endl;
		out << tab << tab << tab << "if (event_queue_int.empty()) return " << (opt.cpp14 ? "boost::none" : "std::nullopt") << ';' << endl;
		out << tab << tab << tab << "event e = event_queue_int.front();" << endl;
		out << tab << tab << tab << "event_queue_int.pop_front();" << endl;
		out << tab << tab << tab << "return e;" << endl;
		out << tab << tab << "}" << endl;
		out << tab << tab << optional_ns << "optional<event> wait_event()" << endl;
		out << tab << tab << "{" << endl;
		out << tab << tab << tab << "std::unique_lock<std::mutex> lock(queue_mutex);" << endl;
		out << tab << tab << tab << "cv.wait(lock, [this]{ return !event_queue_ext.empty() || cancel_wait_; });" << endl;
		out << tab << tab << tab << "if (event_queue_ext.empty()) return " << (opt.cpp14 ? "boost::none" : "std::nullopt") << ';' << endl;
		out << tab << tab << tab << "event e = event_queue_ext.front();" << endl;
		out << tab << tab << tab << "event_queue_ext.pop_front();" << endl;
		out << tab << tab << tab << "return e;" << endl;
		out << tab << tab << "}" << endl;
		out << tab << tab << "void cancel_wait()" << endl;
		out << tab << tab << "{" << endl;
		out << tab << tab << tab << "cancel_wait_ = true;" << endl;
		out << tab << tab << tab << "cv.notify_all();" << endl;
		out << tab << tab << "}" << endl;
		out << tab << tab << "void uncancel() { cancel_wait_ = false; }" << endl;
		out << tab << tab << "bool is_canceled() const { return cancel_wait_; }" << endl;
		out << tab << tab << "std::condition_variable cv;" << endl;
		out << tab << tab << "std::mutex queue_mutex;" << endl;
		out << tab << tab << "bool cancel_wait_ = false;" << endl;
	}
	out << tab << "} model;" << endl;
	out << endl;
}

void cpp_output::gen_state_base()
{
	// state actions class
	out << tab << "class " << state_t() << endl;
	out << tab << "{" << endl;
	out << tab << tab << "public:" << endl;
	out << tab << tab << "virtual ~" << state_t() << "(){}" << endl;

	if (sc.using_parallel) {
		const auto capacity = parallel_capacity(sc.sc().states);
		gen_parallel_state_list(capacity);
		out << "\t\tstatic constexpr std::size_t node_count = " << sc.sc().states.size() + 1 << ";\n";
		out << R"cpp(		using configuration_bits = std::bitset<node_count>;
		using action_fn = void (*)(data_model&);
		using state_fn = state* (*)();
		struct state_range {
			std::size_t first = node_count;
			std::size_t last = 0;
			bool empty() const { return first >= last; }
			void include(std::size_t begin, std::size_t end) {
				if (begin >= end) return;
				first = std::min(first, begin);
				last = std::max(last, end);
			}
		};
		// For a single affected state, a bounded scan is cheaper than
		// shifting the configuration through several words.
		static std::size_t next_set(const configuration_bits &bits, state_range range)
		{
			const auto width = range.last > range.first ? range.last - range.first : 0;
			if (width <= 4) {
				for (auto id = range.first; id < range.last; ++id)
					if (bits[id]) return id;
				return range.last;
			}
			return first_set(bits, range);
		}
		// Scan occupied words, not the inactive gaps between regions.
		static std::size_t first_set(const configuration_bits &bits, state_range range)
		{
			constexpr std::size_t word_bits = std::numeric_limits<unsigned long long>::digits;
			static const configuration_bits mask(~0ULL);
			for (auto i = range.first; i < range.last; i += word_bits) {
				auto word = ((bits >> i) & mask).to_ullong();
				if (word == 0) continue;
#if defined(__GNUC__) || defined(__clang__)
				const auto result = i + static_cast<std::size_t>(__builtin_ctzll(word));
#else
				auto result = i;
				while (!(word & 1)) { word >>= 1; ++result; }
#endif
				return std::min(result, range.last);
			}
			return range.last;
		}
		static constexpr std::size_t active_node_capacity = )cpp" << configuration_capacity(sc.sc().states) << R"cpp(;
		struct ordered_nodes {
			std::array<std::size_t, active_node_capacity> ids;
			std::size_t size = 0;
			void push(std::size_t id) {
				if (size == ids.size()) std::abort();
				ids[size++] = id;
			}
		};
		static void collect_nodes(const configuration_bits &bits, state_range range, ordered_nodes &out)
		{
			if (range.last > range.first && range.last - range.first <= 4) {
				for (auto id = range.first; id < range.last; ++id)
					if (bits[id]) out.push(id);
				return;
			}
			constexpr std::size_t word_bits = std::numeric_limits<unsigned long long>::digits;
			static const configuration_bits mask(~0ULL);
			for (auto base = (range.first / word_bits) * word_bits; base < range.last; base += word_bits) {
				auto word = ((bits >> base) & mask).to_ullong();
				const auto lo = range.first > base ? range.first - base : 0;
				const auto hi = std::min(word_bits, range.last - base);
				word &= (~0ULL << lo) & (~0ULL >> (word_bits - hi));
				while (word != 0) {
#if defined(__GNUC__) || defined(__clang__)
					const auto bit = static_cast<std::size_t>(__builtin_ctzll(word));
#else
					std::size_t bit = 0;
					for (auto rest = word; !(rest & 1); rest >>= 1) ++bit;
#endif
					out.push(base + bit);
					word &= word - 1;
				}
			}
		}
		enum class node_kind { root, atomic, compound, parallel, final };
		struct node_info {
			std::size_t index, parent, subtree_end;
			node_kind kind;
			state_fn object;
			const std::size_t *initial_targets;
			std::size_t initial_count;
			action_fn initial_action;
		};
		struct transition_info {
			std::size_t source, domain, order;
			const std::size_t *targets;
			std::size_t target_count;
			std::size_t cache_slot;
			const char *name;
		};
		static bool descendant(std::size_t child, const node_info &ancestor)
		{
			return child > ancestor.index && child < ancestor.subtree_end;
		}
)cpp";
		gen_parallel_selection(capacity);
	}

	// events
	// generate events for each token, eg:
	// ev.a.b.c =>
	// ev        call '*' - if there
	// ev_a      call ev
	// ev_a_b    call ev_a
	// ev_a_b_c  call ev_a_b

	bool use_base_event = false;
	auto event_set =  get_event_names();
	if (sc.using_parallel && opt.string_events) event_set.insert(""); // Unlisted names without a known prefix.

	for(auto evName : event_set) {
		if(evName == "*"){
			use_base_event = true;
		}
	}

	string ret = state_t() + "*";
	if (sc.using_parallel) ret = "bool";
	string empty = "0";
	if (sc.using_parallel) empty = "false";

	(void)use_base_event;
	for (set<string>::const_iterator i_event = event_set.begin(); i_event != event_set.end(); ++i_event) {

		// event parent
		string parent;
		scxml_parser::slist tokens;

		size_t delim = i_event->rfind(".");
		if (delim != string::npos) parent = i_event->substr(0, delim);

		// event name
		string event;
		if (*i_event != "*") event = "_" + *i_event;

		// replace '.' with '_'
		replace(event.begin(), event.end(), '.', '_');
		replace(parent.begin(), parent.end(), '.', '_');

		out << tab << tab << "virtual " << ret << " event" << event << "(" << classname() << '&';
		if (!sc.using_parallel && (parent.size() || (event.size() && use_base_event))) out << " sc";
		if (sc.using_parallel) out << ", eval_data &eval";
		out << ") { return ";
		string eparams = "(sc)";
		if (sc.using_parallel) out << "false";
		else if (parent.size()) out << "event_" << parent << eparams;
		else if (event.size() && use_base_event) out << "event" << eparams;
		else out << empty;
		out << "; }" << endl;
	}
	string uiparams = '(' + classname() + "&)";
	if (sc.using_parallel) uiparams = '(' + classname() + "&, eval_data&)";
	out << tab << tab << "virtual " << ret << " unconditional" << uiparams << " { return " << empty << "; }" << endl;
	out << tab << tab << "virtual " << ret << " initial" << uiparams << " { return " << empty << "; }" << endl;

	out << endl;

	if(sc.using_parallel) {
		out << R"cpp(		virtual const node_info &node() const = 0;
		virtual void enter_self(data_model&) = 0;
		virtual void exit_self(data_model&) = 0;
)cpp";
	} else {
		out << tab << tab << "template<class T> void enter(data_model&, ...) {}" << endl;
		out << tab << tab << "template<class T> void exit(data_model&, ...) {}" << endl;
		if(sc.using_compound) out << tab << tab << "virtual void exit_to_src(data_model&, const void*) {}" << endl;
	}
	out << tab << tab << "virtual bool in(const void*) { return false; }" << endl;

	// removed - this may require delete() wihich is'nt available in some embedded setups
	//out << tab << tab << "virtual ~" << state_t() << "() {}" << endl;

	out << tab << "};" << endl;
	out << endl;

	if (sc.using_parallel) out << tab << "typedef bool (" << state_t() << "::*event)(" << classname() << "&, state::eval_data&);" << endl;
	else out << tab << "typedef " << ret << " (" << state_t() << "::*event)(" << classname() << "&);" << endl;
	out << endl;
	if(opt.string_events) {
		out << tab << "std::unordered_map<std::string, event> event_map;" << endl;
    if(opt.thread_safe) {
      out << tab << "mutable std::mutex event_map_mutex;" << endl;
    }
	}
}

void cpp_output::gen_parallel_state_list(std::size_t capacity)
{
	out << "\t\tclass state_list {\n"
	    << "\t\t\tstd::array<state*, " << capacity << "> states;\n";
	out << R"cpp(			std::size_t count = 0;
		public:
			using iterator = state**;
			using const_iterator = state* const*;
			state_list() noexcept {} // Only the occupied prefix is initialized.
			state_list(const state_list &other) : count(other.count)
			{
				std::copy(other.begin(), other.end(), begin());
			}
			state_list& operator=(const state_list &other)
			{
				if (this != &other) std::copy(other.begin(), other.end(), begin());
				count = other.count;
				return *this;
			}

			std::size_t size() const { return count; }
			std::size_t capacity() const { return states.size(); }
			bool empty() const { return count == 0; }
			operator bool() const { return !empty(); }
			iterator begin() { return states.data(); }
			const_iterator begin() const { return states.data(); }
			iterator end() { return begin() + count; }
			const_iterator end() const { return begin() + count; }
			state*& operator[](std::size_t i) { return states[i]; }
			state* const& operator[](std::size_t i) const { return states[i]; }

			void push_back(state *entry)
			{
				if (count == capacity()) std::abort();
				states[count++] = entry;
			}

			void clear() { count = 0; }

			// cur_state represents the leaves of a stable configuration.
			// In<T>() reads the bitset, which changes before each entry callback.
			// Merge the already ordered entering leaves with the surviving ones.
		void merge_leaves(const state_list &entered)
		{
				if (entered.empty()) return;
				if (entered.size() > capacity() - count) std::abort();
				auto left = count;
				auto right = entered.size();
				auto write = count + right;
				count = write;
				while (right != 0) {
					if (left != 0 && states[left - 1]->node().index > entered[right - 1]->node().index)
						states[--write] = states[--left];
					else states[--write] = entered[--right];
				}
			}

			void remove_leaves(const std::bitset<)cpp" << sc.sc().states.size() + 1 << R"cpp(> &exits)
			{
				count = std::remove_if(begin(), end(), [&](state *leaf) { return exits[leaf->node().index]; }) - begin();
			}
		};
)cpp";
}

void cpp_output::gen_parallel_selection(std::size_t capacity)
{
	std::size_t shared_count = 0;
	for (const auto *source : shared_transition_sources(sc.sc().states))
		shared_count += source->transitions.size();
	out << R"cpp(		struct eval_data {
			struct candidate {
				const transition_info *info;
				action_fn execute;
				configuration_bits exits;
			};
			const node_info *const *nodes;
			const configuration_bits &configuration;
)cpp"
	    << "\t\t\tstd::array<candidate, " << capacity << "> selected;\n";
	if (shared_count != 0)
		out << "\t\t\tstd::bitset<" << shared_count << "> tested, enabled;\n";
	out << R"cpp(			std::size_t size = 0;
			configuration_bits selected_exits;
			state_range exit_range;

			eval_data(const node_info *const *table, const configuration_bits &active)
				: nodes(table), configuration(active) {}

			configuration_bits exit_set(const transition_info &info) const
			{
				configuration_bits result;
				if (info.target_count != 0) {
					const auto first = info.domain + 1;
					const auto last = nodes[info.domain]->subtree_end;
					// Shift away the states before and after the domain's
					// descendants, then put the remaining bits back in place.
					const auto width = last - first;
					result = (configuration >> first) << (node_count - width);
					result >>= node_count - last;
				}
				return result;
			}

			void add(const candidate &next)
			{
				if ((next.exits & selected_exits).any()) {
					// A conflicting descendant wins. Do not discard any previous
					// candidates until we know this candidate itself survives.
					for (std::size_t i = 0; i < size; ++i) {
						const auto &previous = selected[i];
						if ((previous.exits & next.exits).any() &&
						    !descendant(next.info->source, *nodes[previous.info->source])) return;
					}
					std::size_t kept = 0;
					selected_exits.reset();
					for (std::size_t i = 0; i < size; ++i) {
						if ((selected[i].exits & next.exits).any()) continue;
						selected_exits |= selected[i].exits;
						selected[kept++] = selected[i];
					}
					size = kept;
				}
				selected[size++] = next;
				selected_exits |= next.exits;
				if (next.info->target_count != 0)
					exit_range.include(next.info->domain + 1, nodes[next.info->domain]->subtree_end);
			}

			template<class Condition>
			bool select(const transition_info &info, action_fn execute, Condition condition)
			{
)cpp";
	if (shared_count) {
		out << R"cpp(				// Zero denotes a transition that the batch can encounter only once.
				if (info.cache_slot != 0) {
					const auto id = info.cache_slot - 1;
					if (tested[id]) return enabled[id];
					tested.set(id);
					if (!condition()) return false;
					enabled.set(id);
				} else if (!condition()) return false;
)cpp";
	}
	else out << "\t\t\t\tif (!condition()) return false;\n";
	out << R"cpp(				add({&info, execute, exit_set(info)});
				return true;
			}
		};
)cpp";
}

void cpp_output::gen_state_metadata(const scxml_parser::state &s)
{
	const auto index = state_indices.at(&s);
	const auto end = subtree_ends[index];
	const bool compound = compound_candidates.count(&s) != 0 && !is_parallel(s);
	const bool final = s.type && *s.type == "final";
	const string kind = is_parallel(s) ? "parallel" : compound ? "compound" : final ? "final" : "atomic";
	const string name = "state_" + s.id;
	const auto &initial = s.initial.target;
	if (compound && (initial.empty() || !std::all_of(initial.begin(), initial.end(), [&](const string &id) {
		const auto target = states_by_id.find(id);
		return target != states_by_id.end() && is_state_descendant(*target->second, &s);
	}))) throw std::runtime_error("invalid initial targets for state '" + s.id + "'");

	out << tab << tab << "enum : std::size_t { index = " << index << " };" << endl;
	out << tab << tab << "static const void* id() { return &info(); }" << endl;
	out << tab << tab << "static const state::node_info &info() {" << endl;
	if (compound) {
		out << tab << tab << tab << "static constexpr std::size_t targets[]{";
		const char *comma = "";
		for (const auto &id : initial) {
			out << comma << state_indices.at(states_by_id.at(id));
			comma = ", ";
		}
		out << "};" << endl;
	}
	out << tab << tab << tab << "static constexpr state::node_info metadata{index, parent_t::index, " << end
	    << ", state::node_kind::" << kind << ", &state_object<" << name << ">, ";
	if (compound) {
		out << "targets, " << initial.size() << ", &transition<default_transition_content, &state::initial, " << name;
		for (const auto &id : initial) out << ", state_" << id;
		out << ">::execute";
	} else out << "nullptr, 0, nullptr";
	out << "};" << endl;
	out << tab << tab << tab << "return metadata;" << endl;
	out << tab << tab << '}' << endl;
}

void cpp_output::gen_parallel_state_transitions(const scxml_parser::state &s, std::size_t first_cached_transition)
{
	const auto helpers = transition_helpers(s);
	std::map<string, std::vector<std::pair<std::size_t, string>>> handlers;
	auto event_names = get_event_names();
	if (opt.string_events) event_names.insert("");
	for (std::size_t i = 0; i < s.transitions.size(); ++i) {
		const auto &tr = *s.transitions[i];
		const string action_type = helpers[i] ? "transition_content_" + to_string(i) : "default_transition_content";
		if (helpers[i]) {
			out << tab << tab << "struct " << action_type << " {" << endl;
			out << tab << tab << tab << "template<" << classname() << "::event E, class S, class... D>" << endl;
			out << tab << tab << tab << "struct actions : transition_actions<E, S, D...> {" << endl;
			if (tr.condition) out << tab << tab << tab << tab << "bool condition(data_model &m);" << endl;
			if (!tr.actions.empty()) out << tab << tab << tab << tab << "void enter(data_model &m);" << endl;
			out << tab << tab << tab << "};" << endl;
			out << tab << tab << "};" << endl;
		}
		std::size_t domain = 0;
		if (!tr.target.empty()) {
			auto all_targets_below = [&](const scxml_parser::state *ancestor) {
				return std::all_of(tr.target.begin(), tr.target.end(), [&](const string &id) {
					return is_state_descendant(*states_by_id.at(id), ancestor);
				});
			};
			if (tr.type && *tr.type == "internal" && !is_parallel(s) && compound_candidates.count(&s) && all_targets_below(&s)) {
				domain = state_indices.at(&s);
			} else {
				for (auto p = s.parent.get(); p; p = p->parent.get()) {
					if (!is_parallel(*p) && all_targets_below(p)) {
						domain = state_indices.at(p);
						break;
					}
				}
			}
		}
		out << tab << tab << "static const state::transition_info &transition_info_" << i << "() {" << endl;
		if (!tr.target.empty()) {
			out << tab << tab << tab << "static constexpr std::size_t targets[]{";
			const char *comma = "";
			for (const auto &id : tr.target) {
				out << comma << state_indices.at(states_by_id.at(id));
				comma = ", ";
			}
			out << "};" << endl;
		}
		out << tab << tab << tab << "static constexpr state::transition_info info{index, " << domain << ", "
	    << tr.order << ", " << (tr.target.empty() ? "nullptr" : "targets") << ", " << tr.target.size() << ", "
	    << (first_cached_transition ? first_cached_transition + i : 0) << ", "
	    << cpp_string_literal(tr.event.empty() ? "unconditional" : event_name(tr.event.front())) << "};" << endl;
		out << tab << tab << tab << "return info;" << endl << tab << tab << '}' << endl;

		if (tr.event.empty()) handlers["unconditional"].emplace_back(i, "unconditional");
		else for (const auto &event : event_names) {
			const auto descriptor = std::find_if(tr.event.begin(), tr.event.end(), [&](const string &d) { return event_matches(d, event); });
			if (descriptor != tr.event.end()) handlers[event_name(event)].emplace_back(i, event_name(*descriptor));
		}
	}

	for (const auto &handler : handlers) {
		out << tab << tab << "bool " << handler.first << '(' << classname() << " &sc, eval_data &eval) override {" << endl;
		out << tab << tab << tab << "return ";
		const char *join = "";
		for (const auto &item : handler.second) {
			const auto i = item.first;
			out << join << "transition<" << (helpers[i] ? "transition_content_" + to_string(i) : "default_transition_content")
			    << ", &state::" << item.second << ", state_" << s.id;
			for (const auto &id : s.transitions[i]->target) out << ", state_" << id;
			out << ">().select(sc.model, eval, transition_info_" << i << "())";
			join = "\n\t\t\t    || ";
		}
		out << join << "parent_t::" << handler.first << "(sc, eval);" << endl;
		out << tab << tab << '}' << endl;
	}
}

void cpp_output::gen_state(const scxml_parser::state &state, std::size_t first_cached_transition)
{
	const bool use_ancestor = sc.using_compound; // call parent if condition is false
	const bool parallel_state = state.type && *state.type == "parallel";
	const bool final_state = state.type && *state.type == "final";
	string ret = state_t() + "*";
	if (sc.using_parallel) ret = "bool";

	string parent, prefix;
	if(state.type && *state.type == "inter") prefix = "inter";
	if(state.parent) parent = "state_" + state.parent->id;
	else parent = "scxml";
	string state_classname = prefix + "state_" + state.id;

	out << tab << "struct " << state_classname << " : public ";
	if(final_state && !sc.using_parallel) out << state_final_t();
	else out << state_composite_t();
	out << '<' << state_classname << ", " << parent << '>' << endl;

	out << tab << "{" << endl;

	if (opt.debug == "scxmlgui" || opt.debug == "clog" || opt.debug == "scxmleditor") {
		// todo: use non-trimmed version of state.id
		out << tab << tab << "static std::string debug_name() { return \"" << state.id << "\"; }" << endl;
	}
	if (sc.using_parallel) {
		gen_state_metadata(state);
		gen_parallel_state_transitions(state, first_cached_transition);
		out << tab << "};" << endl << endl;
		return;
	}

	if(state.initial.target.size()) {
		const int sz = state.initial.target.size();
		out << tab << tab << ret << " initial" << "(" << classname() << " &sc) { return transition";
		if (sz > 1) out << sz;
		out << "<&state::initial, " << state_classname;
		for (int i = 0; i < sz; ++i) out << ", state_" << state.initial.target[i];
		string tparams = "(this, sc";
		if (opt.debug == "clog" || opt.debug == "scxmleditor") tparams += ", __func__";
		tparams += ")";
		out << ", internal>()" << tparams << "; }" << endl;
	}

	if (final_state) {
		if (parent == "scxml") {
			// todo: how to handle final in scxml:
			// When the state machine reaches the <final> child of an <scxml> element, it must terminate
			cerr << "warning: root final states is currently not supported." << endl;
		}
		else {
			if (!opt.thread_safe) out << tab << tab << "template<class T> void enter(data_model &m, ...) { final::template enter<T>(m, static_cast<T*>(nullptr)); m.event_queue_int.emplace_back(&state::event_done_" << parent << "); ";
			else out << tab << tab << "template<class T> void enter(data_model &m, ...) { final::template enter<T>(m, static_cast<T*>(nullptr)); m.push_event(&state::event_done_" << parent << "); ";
			out << '}' << endl;
		}
	}

	//events

	// Each descriptor selects the same transition content, keyed by its position in this state.
	const auto helpers = transition_helpers(state);
	std::map<std::string, std::vector<std::size_t>> event_map;
	for (std::size_t i = 0; i < state.transitions.size(); ++i) {
		const auto &tr = *state.transitions[i];
		if (helpers[i]) {
			out << tab << tab << "template<" << classname() << "::event E, class S, class D> struct transition_content_" << i
			    << " : transition_actions<E, S, D> {" << endl;
			if (tr.condition) out << tab << tab << tab << "bool condition(data_model &m);" << endl;
			if (!tr.actions.empty()) out << tab << tab << tab << "void enter(data_model &m);" << endl;
			out << tab << tab << "};" << endl;
		}
		if (tr.event.empty()) {
			event_map["unconditional"].push_back(i);
		}
		else {
			std::set<std::string> seen;
			for (const auto &descriptor : tr.event) {
				const auto event = event_name(descriptor);
				if (seen.insert(event).second) event_map[event].push_back(i);
			}
		}
	}
	
	for (auto mi = event_map.begin(); mi != event_map.end(); ++mi) {

		string indent;
		for (auto t = mi->second.begin(); t != mi->second.end(); ++t) {
			const auto &tr = *state.transitions[*t];
			string target_classname = state_classname;
			const string event = mi->first;
			const bool first = t == mi->second.begin();
			const bool multiple = mi->second.size() > 1 || use_ancestor;
			const bool last = t == mi->second.end() - 1;
			const bool internal = !parallel_state && tr.type && *tr.type == "internal";
			const bool has_target = !tr.target.empty();

			if(has_target) {
				target_classname = "state_" + tr.target.front(); //todo handle multiple targets
			}

			if (first) {
				string s = ret + ' ' + event + "(" + classname() + " &sc";
				s += ") { ";
				if (multiple) s += ret + " s; ";
				s += "return ";
				out << tab << tab << s;
				indent = string(s.size() - 3, ' ');
			}
			else out << tab << tab << indent << "|| ";
			if (multiple) out << "(s = ";
			string tparams = "(this, sc";
			if (opt.debug == "clog" || opt.debug == "scxmleditor") tparams += ", __func__";
			tparams += ")";
			if (helpers[*t]) {
				const string dst = has_target ? target_classname : "no_state";
				out << "transition<&state::" << event << ", " << state_classname << ", " << dst
				    << (has_target && internal ? ", internal" : ", external")
				    << ", transition_content_" << *t << "<&state::" << event << ", "
				    << state_classname << ", " << dst << ">>()" << tparams;
			}
			else if (has_target) {
				// normal transition
				string type_str;
				if (internal) type_str = ", internal";
				out << "transition<&state::" << event << ", " << state_classname << ", " << target_classname << type_str << ">()" << tparams;
			}
			else {
				// transition without target
				out << "transition<&state::" << event << ", " << state_classname << ">()" << tparams;
			}

			string ancestor;
			if (use_ancestor) {
				string pparams = "(sc)";
				ancestor = " || (s = parent_t::" + event + pparams + ")";
			}

			if (multiple && last) out << ")" << ancestor << ", s";
			else if (multiple) out << ")" << endl;
			if (last) out << "; }" << endl;
		}
	}

	out << tab << "};" << endl;
	out << endl;
}

void cpp_output::gen_sc()
{
	const scxml_parser::state_list &states = sc.sc().states;
	const auto event_names = get_event_names();
	if (sc.using_parallel) {
		std::size_t index = 1;
		for (const auto &s : states) {
			state_indices.emplace(s.get(), index++);
			if (!states_by_id.emplace(s->id, s.get()).second)
				throw std::runtime_error("duplicate state id '" + s->id + "'");
			if (s->parent) compound_candidates.insert(s->parent.get());
		}
		subtree_ends = state_subtree_ends(states, state_indices);
	}

	out << "class " << classname() << endl;
	out << "{" << endl;
	out << tab << "public:" << endl;
	out << endl;

	gen_model_decl();
	gen_state_base();
	gen_state_actions_base();
	gen_state_composite_base();
	gen_state_final_base();
	gen_transition_base();

	// dispatch
	if(sc.using_parallel) gen_parallel_dispatch();
	else {
		out << tab << "private: bool dispatch_event(event e)" << endl;
		out << tab << '{' << endl;
		out << tab << tab << "state *next_state;" << endl;
		out << tab << tab << "if ((next_state = (model.cur_state->*e)(*this))) model.cur_state = next_state;" << endl;
		out << tab << tab << "return !!next_state;" << endl;
		out << tab << '}' << endl;
	}
	out << endl;
	out << tab << "public: void dispatch_int(event e = &state::unconditional)" << endl;
	out << tab << "{" << endl;
	if (sc.using_parallel) {
		out << R"cpp(		if (model.finished) return;
		if (e == &state::initial) {
			if (model.configuration[0]) return;
			initialize_configuration();
		} else if (e != &state::unconditional) {
			dispatch_event(e);
		}
		while (!model.finished) {
)cpp";
		if (has_eventless_transitions(states)) out << "\t\t\tif (dispatch_event(&state::unconditional)) continue;\n";
		if (opt.thread_safe) out << "\t\t\tauto e_int = model.pop_event();\n\t\t\tif (!e_int) break;\n\t\t\tdispatch_event(*e_int);\n";
		else out << R"cpp(			if (model.event_queue_int.empty()) break;
			auto e_int = model.event_queue_int.front();
			model.event_queue_int.pop_front();
			dispatch_event(e_int);
)cpp";
	} else {
		out << tab << tab << "bool cont = dispatch_event(e) || dispatch_event(&state::unconditional);" << endl;
		out << tab << tab << "while (cont) {" << endl;
		out << tab << tab << tab << "if ((cont = dispatch_event(&state::initial)));" << endl;
		out << tab << tab << tab << "else if ((cont = dispatch_event(&state::unconditional)));" << endl;
		if(!opt.bare_metal) {
			if (!opt.thread_safe) out << tab << tab << tab << "else if (model.event_queue_int.size()) cont = dispatch_event(model.event_queue_int.front()), model.event_queue_int.pop_front(), cont |= !model.event_queue_int.empty();" << endl;
			else out << tab << tab << tab << "else if (auto next_e = model.pop_event()) cont = dispatch_event(*next_e), cont |= !model.event_queue_int.empty();" << endl;
		}
		out << tab << tab << tab << "else break;" << endl;
	}
	out << tab << tab << "}" << endl;
	if (sc.using_parallel && sc.using_final) out << tab << tab << "if (model.finished) finish_session();" << endl;
	out << tab << "}" << endl;
        out << endl;

   if(opt.bare_metal) {
      out << tab << "void dispatch(event e = &state::unconditional)" << endl;
      out << tab << "{" << endl;
      out << tab << tab << "dispatch_int(e);" << endl;
      out << tab << "}" << endl;
      out << endl;
   }
   else {
      out << tab << "void dispatch_ext()" << endl;
      out << tab << "{" << endl;
      out << tab << tab << "while (" << (sc.using_parallel && sc.using_final ? "!model.finished && " : "") << "!model.event_queue_ext.empty()) {" << endl;
      out << tab << tab << tab << "dispatch_int(model.event_queue_ext.front());" << endl;
       out << tab << tab << tab << "model.event_queue_ext.pop_front();" << endl;
      out << tab << tab << "}" << endl;
      if (sc.using_parallel && sc.using_final) out << tab << tab << "if (model.finished) model.event_queue_ext.clear();" << endl;
      out << tab << "}" << endl;
      out << endl;
      out << tab << "void dispatch(event e = &state::unconditional)" << endl;
      out << tab << "{" << endl;
      if (sc.using_parallel) out << tab << tab << "if (model.finished) return;" << endl;
      out << tab << tab << "model.event_queue_ext.push_back(e);" << endl;
      out << tab << tab << "if (model.event_queue_ext.size() == 1) do dispatch_ext(); while (!model.event_queue_ext.empty());" << endl;
      out << tab << "}" << endl;
      out << endl;
   }

	// dispatch by name
	if(opt.string_events) {
		const char *unmatched = sc.using_parallel ? "&state::event_" : event_names.count("*") ? "&state::event" : "&state::unconditional";
		out << tab << "public: void dispatch(const std::string& ev_name, " << any_ns << "any data = " << any_ns << "any())" << endl;
		out << tab << "{" << endl;
		if(opt.thread_safe) {
			out << tab << tab << "event_map_mutex.lock();" << endl;
		}
		out << tab << tab << "model._event.name = ev_name;" << endl;
		out << tab << tab << "model._event.data = data;" << endl;

		out << tab << tab << "auto event_it = event_map.find(ev_name);" << endl;
		out << tab << tab << "if(event_it != event_map.end()) {" << endl;
		if(opt.thread_safe) {
			out << tab << tab << tab << "event_map_mutex.unlock();" << endl;
		}
		out << tab << tab << tab << "dispatch(event_it->second);" << endl;
		out << tab << tab << tab << "return;" << endl;
		out << tab << tab << '}' << endl;
		if(opt.thread_safe) {
			out << tab << tab << "event_map_mutex.unlock();" << endl;
		}
		out << tab << tab << "std::string name(ev_name);" << endl;
		out << tab << tab << "do {" << endl;
		out << tab << tab << tab << "// name not found -> remove the last part and try again" << endl;
		out << tab << tab << tab << "auto last_dot = name.rfind('.');" << endl;
		out << tab << tab << tab << "if(last_dot == std::string::npos) break;" << endl;
		out << tab << tab << tab << "name.erase(last_dot);" << endl;
		if(opt.thread_safe) {
			out << tab << tab << tab << "event_map_mutex.lock();" << endl;
		}
		out << tab << tab << tab << "event_it = event_map.find(name);" << endl;
		out << tab << tab << tab << "if(event_it != event_map.end()) {" << endl;
		out << tab << tab << tab << tab << "auto ev = event_it->second;" << endl;
		out << tab << tab << tab << tab << "event_map[ev_name] = ev; // cache the event name" << endl;
		if(opt.thread_safe) {
			out << tab << tab << tab << tab << "event_map_mutex.unlock();" << endl;
		}
		out << tab << tab << tab << tab << "dispatch(ev);" << endl;
		out << tab << tab << tab << tab << "return;" << endl;
		out << tab << tab << tab << '}' << endl;
		if(opt.thread_safe) {
			out << tab << tab << tab << "event_map_mutex.unlock();" << endl;
		}
		out << tab << tab << "} while (! name.empty());" << endl;
		out << tab << tab << "// signal name not found or empty" << endl;
		if(opt.thread_safe) {
			out << tab << tab << "event_map_mutex.lock();" << endl;
		}
		out << tab << tab << "event_map[ev_name] = " << unmatched << "; // cache the event name" << endl;
		if(opt.thread_safe) {
			out << tab << tab << "event_map_mutex.unlock();" << endl;
		}
		out << tab << tab << "dispatch(" << unmatched << ");" << endl;
		out << tab << "}" << endl;
	}

	if (opt.thread_safe) {
		out << tab << "void dispatch_loop()" << endl;
		out << tab << "{" << endl;
		out << tab << tab << "while (" << (sc.using_parallel && sc.using_final ? "!model.finished && " : "") << "!model.is_canceled()) {" << endl;
		out << tab << tab << tab << "auto e = model.wait_event();" << endl;
		out << tab << tab << tab << "if (e) dispatch(*e);" << endl;
		out << tab << tab << "}" << endl;
		out << tab << "}" << endl;
		out << endl;
	}
	gen_model_base();

	// constructor
	if (opt.cpp14 || opt.bare_metal) out << tab << classname() << "(user_model *user = nullptr)" << endl;
	else out << tab << classname() << "(user_model *user = nullptr, std::pmr::memory_resource* allocator = std::pmr::get_default_resource())" << endl;
	out << tab << ": ";
	if(opt.string_events && ! event_names.empty()) {
		out << "event_map{";
		const char* delim("");
		for(auto ev_name : event_names) {
			out << delim << "{\"" << ev_name << "\", &" << classname() << "::state::" << event_name(ev_name) << "}";
			delim = ", ";
		}
		out << "}" << endl;
		out << tab << ", ";
	}
	if (opt.cpp14 || opt.bare_metal) out << "model(user)" << endl;
	else out << "model(user, allocator)" << endl;

	out << tab << "{" << endl;
	if (!sc.using_parallel) out << tab << tab << "model.cur_state = get_state<scxml>();" << endl;
   if(!opt.bare_metal) {
      out << tab << tab << "model.event_queue_ext.push_back(&state::initial);" << endl;
   }
	out << tab << "}" << endl;

	// init
	out << endl;
  out << tab << "void init() {";
	if(opt.debug == "scxmleditor") out << " if (model.debug) std::clog << \"@@@\" << std::endl;";
  if(opt.bare_metal) {
      out << tab << " dispatch_int(&state::initial); }" << endl;
  }
  else {
      out << tab << " dispatch_ext(); }" << endl;
  }
	out << endl;

	//scxml base
	out << tab << "struct scxml : public composite<scxml, state>" << endl;
	out << tab << "{" << endl;

	if (opt.debug == "scxmlgui" || opt.debug == "clog" || opt.debug == "scxmleditor") {
		// todo: use non-trimmed version of state.id
		out << tab << tab << "static std::string debug_name() { return \"scxml\"; }" << endl;
	}

	if (sc.using_parallel) {
		out << tab << tab << "enum : std::size_t { index = 0 };" << endl;
		out << tab << tab << "static const void* id() { return &info(); }" << endl;
		out << tab << tab << "static const state::node_info &info() {" << endl;
		out << tab << tab << tab << "static constexpr std::size_t targets[]{";
		const char *comma = "";
		for (const auto &id : sc.sc().initial.target) {
			out << comma << state_indices.at(states_by_id.at(id));
			comma = ", ";
		}
		out << "};" << endl;
		// The document wrapper has no parent; its own index is the sentinel.
		out << tab << tab << tab << "static constexpr state::node_info metadata{index, index, state::node_count, state::node_kind::root, &state_object<scxml>, targets, "
		    << sc.sc().initial.target.size() << ", &transition<default_transition_content, &state::initial, scxml";
		for (const auto &id : sc.sc().initial.target) out << ", state_" << id;
		out << ">::execute};" << endl;
		out << tab << tab << tab << "return metadata;" << endl << tab << tab << '}' << endl;
	} else {
		out << tab << tab << state_t() << "* initial(" << classname() << "&sc) { return transition<&state::initial, scxml, state_"
		    << sc.sc().initial.target.front() << ", internal>()(this, sc";
		if (opt.debug == "clog" || opt.debug == "scxmleditor") out << ", __func__";
		out << "); }" << endl;
	}
	out << tab << "};" << endl;
	out << endl;
	
	// states
	const auto shared = sc.using_parallel ? shared_transition_sources(states) : std::set<const scxml_parser::state *>{};
	std::size_t cache_slot = 1;
	for (const auto &s : states) {
		const bool has_shared_transitions = shared.count(s.get()) != 0;
		gen_state(*s, has_shared_transitions ? cache_slot : 0);
		if (has_shared_transitions) cache_slot += s->transitions.size();
	}

	// get_state
	if (sc.using_parallel) {
		out << "\tprivate:\n\ttemplate<class T> static state* state_object() { static T t; return &t; }\n\tpublic:\n"
		    << "\ttemplate<class T> T* get_state() { return static_cast<T*>(state_object<T>()); }\n";
	} else {
	out << tab << "template<class T> T* get_state()" << endl;
	out << tab << '{' << endl;
	out << tab << tab << "static T t;" << endl;
	out << tab << tab << "return &t;" << endl;
	out << tab << "}" << endl;
	}

	out << "};" << endl;
	out << endl;
}

void cpp_output::gen_parallel_dispatch()
{
	out << R"cpp(	private:
	using node_info = state::node_info;
	using node_kind = state::node_kind;
	using configuration_bits = state::configuration_bits;

	static const node_info *const *nodes()
	{
		static const node_info *const table[]{&scxml::info())cpp";
	for (const auto &s : sc.sc().states) out << ", &state_" << s->id << "::info()";
	out << R"cpp(};
		return table;
	}

	struct entry_plan {
		configuration_bits enter, defaults;
		state::state_range range;
	};

	// Close targets under their ancestors, then do a preorder pass to fill
	// missing parallel regions and expand compound states' default targets.
	// All added descendants come after their parents in the node table.
	static void add_path(entry_plan &plan, std::size_t target, std::size_t domain)
	{
		const auto table = nodes();
		for (auto id = target; id != domain; id = table[id]->parent) {
			if (plan.enter[id]) break;
			plan.enter.set(id);
			plan.range.include(id, table[id]->subtree_end);
		}
	}

	static void add_targets(entry_plan &plan, const std::size_t *targets,
	                        std::size_t count, std::size_t domain)
	{
		for (std::size_t i = 0; i < count; ++i) add_path(plan, targets[i], domain);
	}

	static void complete_entry_plan(entry_plan &plan)
	{
		const auto table = nodes();
		for (auto id = state::next_set(plan.enter, plan.range); id < plan.range.last;
		     id = state::next_set(plan.enter, {id + 1, plan.range.last})) {
			const auto &node = *table[id];
			if (node.kind == node_kind::parallel) {
				for (auto child = id + 1; child < node.subtree_end; child = table[child]->subtree_end)
					plan.enter.set(child);
			} else if (node.kind == node_kind::compound) {
				bool has_child = false;
				for (auto child = id + 1; child < node.subtree_end; child = table[child]->subtree_end) {
					if (plan.enter[child]) { has_child = true; break; }
				}
				if (!has_child) {
					plan.defaults.set(id);
					add_targets(plan, node.initial_targets, node.initial_count, id);
				}
			}
		}
	}

	void exit_states(const configuration_bits &exits, state::state_range range)
	{
		if (!exits.any()) return;
		const auto table = nodes();
		state::ordered_nodes order;
		state::collect_nodes(exits, range, order);
		for (auto i = order.size; i != 0;) {
			const auto id = order.ids[--i];
			const auto &node = *table[id];
			node.object()->exit_self(model);
			model.configuration.reset(id);
		}
		model.cur_state.remove_leaves(exits);
	}
)cpp";

	if (sc.using_final) {
		out << R"cpp(
	bool in_final_state(std::size_t id) const
	{
		const auto table = nodes();
		if (table[id]->kind == node_kind::parallel) {
			for (auto child = id + 1; child < table[id]->subtree_end; child = table[child]->subtree_end)
				if (!in_final_state(child)) return false;
			return true;
		}
		if (table[id]->kind == node_kind::compound) {
			for (auto child = id + 1; child < table[id]->subtree_end; child = table[child]->subtree_end)
				if (model.configuration[child] && table[child]->kind == node_kind::final) return true;
		}
		return false;
	}

	void queue_done(std::size_t id)
	{
		switch (id) {
)cpp";
		std::set<std::size_t> done_states;
		for (const auto &s : sc.sc().states) {
			if (is_parallel(*s)) done_states.insert(state_indices.at(s.get()));
			if (s->type && *s->type == "final" && s->parent) done_states.insert(state_indices.at(s->parent.get()));
		}
		for (auto id : done_states) {
			out << "\t\tcase " << id << ": ";
			if (opt.thread_safe) out << "model.push_internal_event(";
			else out << "model.event_queue_int.emplace_back(";
			out << "&state::" << event_name("done.state." + sc.sc().states[id - 1]->id) << "); break;\n";
		}
		out << R"cpp(		default: break;
		}
	}

	void finish_session()
	{
		const auto exits = model.configuration;
		exit_states(exits, {1, state::node_count});
		model.configuration.reset(0);
		model.event_queue_int.clear();
	}
)cpp";
	}

	out << R"cpp(
	void enter_states(entry_plan &plan)
	{
		if (plan.range.empty()) return;
		complete_entry_plan(plan);
		const auto table = nodes();
		state::ordered_nodes order;
		state::collect_nodes(plan.enter, plan.range, order);
		state::state_list entered;
		for (std::size_t i = 0; i < order.size; ++i) {
			const auto id = order.ids[i];
			const auto &node = *table[id];
			auto object = node.object();
			model.configuration.set(id);
			if (node.kind == node_kind::atomic || node.kind == node_kind::final)
				entered.push_back(object);
			object->enter_self(model);
			if (plan.defaults[id]) node.initial_action(model);
)cpp";
	if (sc.using_final) {
		out << R"cpp(			if (node.kind == node_kind::final) {
				if (node.parent == 0) model.finished = true;
				else {
					queue_done(node.parent);
					for (auto p = table[node.parent]->parent; table[p]->kind == node_kind::parallel;
					     p = table[p]->parent) {
						if (!in_final_state(p)) break;
						queue_done(p);
					}
				}
			}
)cpp";
	}
	out << R"cpp(		}
		model.cur_state.merge_leaves(entered);
	}

	void initialize_configuration()
	{
		model.configuration.set(0);
		const auto &root = scxml::info();
		root.initial_action(model);
		entry_plan entry;
		add_targets(entry, root.initial_targets, root.initial_count, 0);
		enter_states(entry);
	}

	bool dispatch_event(event e)
	{
		state::eval_data eval(nodes(), model.configuration);
		for (auto leaf : model.cur_state) (leaf->*e)(*this, eval);
		if (eval.size == 0) return false;

		// Selection is complete. An SCXML microstep exits the union of the
		// exit sets, executes the selected content, then enters the union
		// of the entry sets. No transition can see another's entries early.
		exit_states(eval.selected_exits, eval.exit_range);
		for (std::size_t i = 1; i < eval.size; ++i) {
			auto selected = eval.selected[i];
			auto j = i;
			for (; j != 0 && selected.info->order < eval.selected[j - 1].info->order; --j)
				eval.selected[j] = eval.selected[j - 1];
			eval.selected[j] = selected;
		}
		entry_plan entry;
		for (std::size_t i = 0; i < eval.size; ++i) {
			const auto &selected = eval.selected[i];
			const auto &info = *selected.info;
)cpp";
	if (opt.debug == "clog" || opt.debug == "scxmlgui") {
		out << "\t\t\ttrace_transition(info, " << (opt.debug == "clog" ? "nullptr" : "\"3 \"") << ");\n";
	} else if (opt.debug == "scxmleditor") {
		out << "\t\t\tif (model.debug) std::clog << \"12@\" << model._name << '@' << info.name << '@' << std::endl;\n";
	}
	out << R"cpp(			selected.execute(model);
			add_targets(entry, info.targets, info.target_count, info.domain);
)cpp";
	if (opt.debug == "scxmleditor") out << "\t\t\tif (model.debug) std::clog << \"13@\" << model._name << '@' << info.name << '@' << std::endl;\n";
	out << R"cpp(		}
		enter_states(entry);
)cpp";
	if (opt.debug == "scxmlgui") {
		out << R"cpp(		for (std::size_t i = 0; i < eval.size; ++i)
			trace_transition(*eval.selected[i].info, "2 ");
)cpp";
	}
	out << R"cpp(		return true;
	}
)cpp";
	if (opt.debug == "clog" || opt.debug == "scxmlgui") {
		out << R"cpp(
	static const char* state_name(std::size_t id)
	{
		static constexpr const char *names[]{"scxml")cpp";
		for (const auto &s : sc.sc().states) out << ", " << cpp_string_literal(s->id);
		out << R"cpp(};
		return names[id];
	}

	void trace_transition(const state::transition_info &info, const char *prefix)
	{
		if (!model.debug) return;
		if (prefix) std::clog << prefix;
		else std::clog << ")cpp" << classname() << R"cpp(: transition [" << info.name << "] ";
		std::clog << state_name(info.source);
		if (info.target_count != 0 || prefix) {
			std::clog << " -> ";
			if (info.target_count == 0) std::clog << state_name(info.source);
			for (std::size_t i = 0; i < info.target_count; ++i) {
				if (i) std::clog << ", ";
				std::clog << state_name(info.targets[i]);
			}
		}
		std::clog << std::endl;
	}
)cpp";
	}
}

void cpp_output::gen_action_part_log(scxml_parser::action &a)
{
	const string label = a.attr["label"];
	const string expr = a.attr["expr"];

	//out << tab << tab << "// " << a.type << " label=" << label << " expr=" << expr << endl;
	out << tab << tab << "std::clog";
	if(label.size()) out << " << \"[" << label << "] \""; 
	out << " << \"" << expr << "\" << std::endl;" << endl;
}

void cpp_output::gen_action_part_assign(scxml_parser::action &a)
{
	const string location = a.attr["location"];
	const string expr = a.attr["expr"];

	//out << tab << tab << "// " << a.type << " location=" << location << " expr=" << expr << endl;
	out << tab << tab << location << " = " << expr << ';' << endl;
}

void cpp_output::gen_action_part_script(scxml_parser::action &a)
{
	const string expr = a.attr["expr"];

	//out << tab << tab << "// " << a.type << " expr=" << expr << endl;
	//out << tab << tab << expr << endl;
	out << tab << tab << regex_replace(expr, regex("([^\\\\]\\s*[\\r\\n])\\s*"), string("$1") + tab + tab) << endl;
}

void cpp_output::gen_action_part_raise(scxml_parser::action &a)
{
	const string ev = a.attr["event"];

	//out << tab << tab << "// " << a.type << " event=" << ev << endl;
	if (!opt.thread_safe) out << tab << tab << "event_queue_int.emplace_back(&" << classname() << "::state::" <<  event_name(ev)  << ");" << endl;
	else out << tab << tab << (sc.using_parallel ? "push_internal_event(&" : "push_event(&") << classname() << "::state::" << event_name(ev) << ");" << endl;
}

void cpp_output::gen_action_part(scxml_parser::action &a)
{
	if(a.type == "raise") {
		if(opt.bare_metal) cerr << "warning: raise ignored for bare-metal" << endl;
		else gen_action_part_raise(a);
	}
	else if(a.type == "log") gen_action_part_log(a);
	else if(a.type == "assign") gen_action_part_assign(a);
	else if(a.type == "script") gen_action_part_script(a);
	else {
		out << tab << tab << "// warning: unknown action type '" << a.type << "'" << endl;
		cerr << "warning: unknown action type '" << a.type << "'" << endl;
	}
}

void cpp_output::gen_condition_part_In(string cond)
{
	// convert 'In' to C++ syntax
	string s;
	size_t n;
        s = "('", n = 0; 
	while ((n = cond.find(s, n)) != std::string::npos) cond.replace(n, s.size(), "<state_");
	s = "')", n = 0; 
	while ((n = cond.find(s, n)) != std::string::npos) cond.replace(n, s.size(), ">()");
	out << tab << tab << "return " << cond << ';' << endl;
}

void cpp_output::gen_condition_part(string cond)
{
	if (cond.find("In(") == 0) gen_condition_part_In(cond);
	else out << tab << tab << "return " << cond << ';' << endl;
}

void cpp_output::gen_with_begin(bool cond)
{
	string ret = "void";
	if (cond) ret = "bool";
	out << tab << "struct with : " << classname() << "::data_model { " << ret << " operator ()() { // 'with' construct, to bring model variables in scope" << endl;
}

void cpp_output::gen_with_end(bool cond)
{
	string ret;
	if (cond) {
		ret = " return";
	}
	out << tab << "}};" << ret << " static_cast<with&>(m)();" << endl;
}
	
void cpp_output::gen_actions()
{
	const scxml_parser::state_list &states = sc.sc().states;
	for (scxml_parser::state_list::const_iterator s = states.begin(); s != states.end(); ++s) {

		// entry actions
		if(s->get()->entry_actions.size()) {
			out << "template<> inline void " << classname() << "::state_actions<" << classname() << "::state_" << s->get()->id << ">::enter(" << classname() << "::data_model &m)" << endl;
			out << '{' << endl;
			gen_with_begin(false);
			for (scxml_parser::plist<scxml_parser::action>::const_iterator i = s->get()->entry_actions.begin(); i != s->get()->entry_actions.end(); ++i) {
				gen_action_part(*i->get());
			}
			gen_with_end(false);
			out << '}' << endl;
			out << endl;
		}

		// exit actions
		if(s->get()->exit_actions.size()) {
			out << "template<> inline void " << classname() << "::state_actions<" << classname() << "::state_" << s->get()->id << ">::exit(" << classname() << "::data_model &m)" << endl;
			out << '{' << endl;
			gen_with_begin(false);
			for (scxml_parser::plist<scxml_parser::action>::const_iterator i = s->get()->exit_actions.begin(); i != s->get()->exit_actions.end(); ++i) {
				gen_action_part(*i->get());
			}
			gen_with_end(false);
			out << '}' << endl;
			out << endl;
		}

		// initial actions
		if(s->get()->initial.actions.size()) {
			out << "template<> inline void " << classname() << "::transition_actions<&" << classname() << "::state::initial, " << classname() << "::state_" << s->get()->id;
			for(scxml_parser::slist::const_iterator ai = s->get()->initial.target.begin(); ai != s->get()->initial.target.end(); ++ai) {
				out << ", " << classname() << "::state_" << *ai;
			}
			out << ">::enter(" << classname() << "::data_model &m)" << endl;
			out << '{' << endl;
			gen_with_begin(false);
			for (scxml_parser::plist<scxml_parser::action>::const_iterator i = s->get()->initial.actions.begin(); i != s->get()->initial.actions.end(); ++i) {
				gen_action_part(*i->get());
			}
			gen_with_end(false);
			out << '}' << endl;
			out << endl;
		}

		// Use the public key for unique single-event transitions; keep inline
		// content separate when the key is shared or there is an event list.
		const auto &transitions = s->get()->transitions;
		const auto helpers = transition_helpers(*s->get());
		for (std::size_t i = 0; i < transitions.size(); ++i) {
			const auto &tr = *transitions[i];
			if (!has_inline_content(tr)) continue;
			const string source = classname() + "::state_" + s->get()->id;
			string declaration, scope;
			if (helpers[i]) {
				if (sc.using_parallel) {
					declaration = "template<" + classname() + "::event E, class S, class... D> inline ";
					scope = source + "::transition_content_" + to_string(i) + "::actions<E, S, D...>::";
				} else {
					declaration = "template<" + classname() + "::event E, class S, class D> inline ";
					scope = source + "::transition_content_" + to_string(i) + "<E, S, D>::";
				}
			}
			else {
				const string event = tr.event.empty() ? "unconditional" : event_name(tr.event.front());
				declaration = "template<> inline ";
				scope = classname() + "::transition_actions<&" + classname() + "::state::" + event + ", " + source;
				if (sc.using_parallel) {
					for (const auto &id : tr.target) scope += ", " + classname() + "::state_" + id;
				} else if (!tr.target.empty()) scope += ", " + classname() + "::state_" + tr.target.front();
				scope += ">::";
			}
			if (!tr.actions.empty()) {
				out << declaration << "void " << scope << "enter(" << classname() << "::data_model &m)" << endl;
				out << '{' << endl;
				gen_with_begin(false);
				for (const auto &action : tr.actions) {
					gen_action_part(*action);
				}
				gen_with_end(false);
				out << '}' << endl;
				out << endl;
			}
			if (tr.condition) {
				out << declaration << "bool " << scope << "condition(" << classname() << "::data_model &m)" << endl;
				out << '{' << endl;
				gen_with_begin(true);
				gen_condition_part(*tr.condition);
				gen_with_end(true);
				out << '}' << endl;
				out << endl;
			}
		}
		//out << endl;
	}
}

void cpp_output::trim()
{
	const scxml_parser::state_list &states = sc.sc().states;
	map<string, string> changes;

	// remove '.*' postfix in events
	// replace '-' with '_' in event names
	for (scxml_parser::state_list::const_iterator istate = states.begin(); istate != states.end(); ++istate) {
		for (scxml_parser::transition_list::const_iterator itrans = istate->get()->transitions.begin(); itrans != istate->get()->transitions.end(); ++itrans) {
			for (scxml_parser::slist::iterator ievent = itrans->get()->event.begin(); ievent != itrans->get()->event.end(); ++ievent) {
				if (ievent->size() >= 2 && string(ievent->rbegin(), ievent->rbegin() + 2) == "*.") ievent->erase(ievent->size()-2, 2);
				string org = *ievent;
				replace(ievent->begin(), ievent->end(), '-', '_');
				if (org != *ievent) changes[org] = *ievent;
			}

		}
	}

	// replace above event changes in actions as well
	for (scxml_parser::state_list::const_iterator istate = states.begin(); istate != states.end(); ++istate) {
		for (scxml_parser::transition_list::const_iterator itrans = istate->get()->transitions.begin(); itrans != istate->get()->transitions.end(); ++itrans) {
			// transition actions
			for (scxml_parser::plist<scxml_parser::action>::const_iterator iaction = itrans->get()->actions.begin(); iaction != itrans->get()->actions.end(); ++iaction) {
				for (map<string, string>::iterator iattr = iaction->get()->attr.begin(); iattr != iaction->get()->attr.end(); ++iattr) {
					for (map<string, string>::iterator ichanges = changes.begin(); ichanges != changes.end(); ++ichanges) {
						iattr->second = regex_replace(iattr->second, regex(ichanges->first), ichanges->second);
					}
				}
			}
		}

		// entry actions
		for (scxml_parser::plist<scxml_parser::action>::const_iterator ai = istate->get()->entry_actions.begin(); ai != istate->get()->entry_actions.end(); ++ai) {
			for (map<string, string>::iterator iattr = ai->get()->attr.begin(); iattr != ai->get()->attr.end(); ++iattr) {
				for (map<string, string>::iterator ichanges = changes.begin(); ichanges != changes.end(); ++ichanges) {
					iattr->second = regex_replace(iattr->second, regex(ichanges->first), ichanges->second);
				}
			}
		}

		// exit actions
		for (scxml_parser::plist<scxml_parser::action>::const_iterator ai = istate->get()->exit_actions.begin(); ai != istate->get()->exit_actions.end(); ++ai) {
			for (map<string, string>::iterator iattr = ai->get()->attr.begin(); iattr != ai->get()->attr.end(); ++iattr) {
				for (map<string, string>::iterator ichanges = changes.begin(); ichanges != changes.end(); ++ichanges) {
					iattr->second = regex_replace(iattr->second, regex(ichanges->first), ichanges->second);
				}
			}
		}
	}
}

void cpp_output::gen()
{
	if (opt.bare_metal && sc.using_parallel) {
		cerr << "error: parallel states is not supported with bare metal C++" << endl;
		exit(1);
	}
	if (opt.bare_metal && sc.using_final) {
		cerr << "error: final states is not supported with bare metal C++" << endl;
		exit(1);
	}
	if (opt.bare_metal && sc.using_compound) {
		cerr << "error: Hierarchical states is not currenty supported with bare metal C++" << endl;
		exit(1);
	}
	if (opt.bare_metal && (opt.debug == "clog" || opt.debug == "scxmlgui" || opt.debug == "scxmleditor")) {
		cerr << "error: The debug option is not currenty supported with bare metal C++" << endl;
		exit(1);
	}
	if (opt.bare_metal && opt.thread_safe) {
		cerr << "error: The threadsafe option is not currenty supported with bare metal C++" << endl;
		exit(1);
	}
	if (opt.bare_metal && opt.string_events) {
		cerr << "error: String events are not supported with bare metal C++" << endl;
		exit(1);
	}

	// include guard
	out << "// This file is automatically generated by scxmlcc (version " << version() << ")" << endl;
	out << "// For more information, see http://scxmlcc.org" << endl;
	out << endl;
	out << "#ifndef SC_" << boost::to_upper_copy(sc.sc().name) << "_INCLUDED" << endl;
	out << "#define SC_" << boost::to_upper_copy(sc.sc().name) << "_INCLUDED" << endl;
	out << endl;

	if(sc.using_parallel) {
		out << "#include <array>" << endl;
		out << "#include <bitset>" << endl;
		out << "#include <algorithm>" << endl;
		out << "#include <cstdlib>" << endl;
		out << "#include <limits>" << endl;
	}
	if(!opt.bare_metal) {
		out << "#include <deque>" << endl;
		out << "#include <string>" << endl;
	}
	if(opt.thread_safe) {
		out << "#include <condition_variable>" << endl;
		out << "#include <mutex>" << endl;
		if(opt.cpp14) {
			out << "#include <boost/optional.hpp>" << endl;
		} else {
			out << "#include <optional>" << endl;
		}
	}
	if(opt.string_events) {
		out << "#include <unordered_map>" << endl;
		if(opt.cpp14) {
			out << "#include <boost/any.hpp>" << endl;
		} else {
			out << "#include <any>" << endl;
		}
	}
	if(sc.using_log || opt.debug == "clog" || opt.debug == "scxmlgui" || opt.debug == "scxmleditor") {
		out << "#include <iostream>" << endl;
	}
        if(!opt.cpp14 && !opt.bare_metal) {
		out << "#include <memory_resource>" << endl;
        }
	out << endl;

	if(! sc.sc().scripts.empty()) {
		out << "// user initialisations" << endl;
		for(const auto& script : sc.sc().scripts) {
			// this would work, but ugly indention:
			// gen_action_part(*script);
			out << script->attr["expr"] << endl;
		}
		out << endl;
	}

	if(!opt.ns.empty()) {
		out << "namespace " << opt.ns << " {" << endl;
	}
	trim();
	gen_sc();
	gen_actions();

	if(!opt.ns.empty()) {
		out << "} //namespace " << opt.ns << endl;
	}
	// end of include guard
	out << "#endif" << endl;

}
