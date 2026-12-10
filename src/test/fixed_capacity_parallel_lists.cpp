#include "fixed_capacity_parallel_lists.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory_resource>
#include <new>

#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace {

bool allocation_tracking_enabled = false;
std::size_t ordinary_new_calls = 0;
std::size_t armed_new_calls = 0;

// Count replaceable global scalar/array allocation calls, including aligned
// and nothrow overloads. Placement forms and direct malloc calls are outside
// this counter; the event queues use a fixed PMR buffer with null upstream.
void record_new_call()
{
   ++ordinary_new_calls;
   if (allocation_tracking_enabled) {
      ++armed_new_calls;
   }
}

void* allocate_aligned(std::size_t size, std::size_t alignment)
{
   if (size == 0) {
      size = 1;
   }
#if defined(_MSC_VER)
   void* ptr = _aligned_malloc(size, alignment);
#else
   if (size > static_cast<std::size_t>(-1) - (alignment - 1)) {
      throw std::bad_alloc();
   }
   const std::size_t rounded_size = ((size + alignment - 1) / alignment) * alignment;
   void* ptr = std::aligned_alloc(alignment, rounded_size);
#endif
   if (ptr == nullptr) {
      throw std::bad_alloc();
   }
   return ptr;
}

void free_aligned(void* ptr) noexcept
{
#if defined(_MSC_VER)
   _aligned_free(ptr);
#else
   std::free(ptr);
#endif
}

bool verify_active_configuration(sc_fixed_capacity_parallel_lists& machine, bool config_a)
{
   const std::size_t expected_size = 4;
   if (machine.model.cur_state.size() != expected_size) {
      return false;
   }

   // Exercise the state-list's size, range, and indexed-access interfaces.
   for (std::size_t i = 0; i < expected_size; ++i) {
      if (machine.model.cur_state[i] == nullptr) {
         return false;
      }
   }
   std::size_t ranged_states = 0;
   for (const auto* active : machine.model.cur_state) {
      if (active == nullptr) {
         return false;
      }
      ++ranged_states;
   }
   if (ranged_states != expected_size) {
      return false;
   }

   if (config_a) {
      return machine.model.In<sc_fixed_capacity_parallel_lists::state_a_left_leaf>() &&
             machine.model.In<sc_fixed_capacity_parallel_lists::state_a_nested_one>() &&
             machine.model.In<sc_fixed_capacity_parallel_lists::state_a_nested_two>() &&
             machine.model.In<sc_fixed_capacity_parallel_lists::state_a_right_leaf>() &&
             !machine.model.In<sc_fixed_capacity_parallel_lists::state_b_left_leaf>() &&
             !machine.model.In<sc_fixed_capacity_parallel_lists::state_config_b>();
   }

   return machine.model.In<sc_fixed_capacity_parallel_lists::state_b_left_leaf>() &&
          machine.model.In<sc_fixed_capacity_parallel_lists::state_b_nested_one>() &&
           machine.model.In<sc_fixed_capacity_parallel_lists::state_b_nested_two>() &&
           machine.model.In<sc_fixed_capacity_parallel_lists::state_b_right_leaf>() &&
          !machine.model.In<sc_fixed_capacity_parallel_lists::state_a_left_leaf>() &&
          !machine.model.In<sc_fixed_capacity_parallel_lists::state_config_a>();
}

} // namespace

void* operator new(std::size_t size)
{
   record_new_call();
   if (void* ptr = std::malloc(size == 0 ? 1 : size)) {
      return ptr;
   }
   throw std::bad_alloc();
}

void* operator new[](std::size_t size)
{
   record_new_call();
   if (void* ptr = std::malloc(size == 0 ? 1 : size)) {
      return ptr;
   }
   throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
   record_new_call();
   return allocate_aligned(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
   record_new_call();
   return allocate_aligned(size, static_cast<std::size_t>(alignment));
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
   try {
      return ::operator new(size);
   }
   catch (...) {
      return nullptr;
   }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
   try {
      return ::operator new[](size);
   }
   catch (...) {
      return nullptr;
   }
}

void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
   try {
      return ::operator new(size, alignment);
   }
   catch (...) {
      return nullptr;
   }
}

void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
   try {
      return ::operator new[](size, alignment);
   }
   catch (...) {
      return nullptr;
   }
}

void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete[](void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { std::free(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { std::free(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { free_aligned(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { free_aligned(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { free_aligned(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { free_aligned(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { ::operator delete(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { ::operator delete[](ptr); }
void operator delete(void* ptr, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
   ::operator delete(ptr, alignment);
}
void operator delete[](void* ptr, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
   ::operator delete[](ptr, alignment);
}

struct sc_fixed_capacity_parallel_lists::user_model
{
   std::size_t entries = 0;
   std::size_t exits = 0;
   std::size_t entry_root_queries = 0;
   std::size_t exit_root_queries = 0;
};

template<> void
sc_fixed_capacity_parallel_lists::state_actions<sc_fixed_capacity_parallel_lists::state_config_a>::enter(
   sc_fixed_capacity_parallel_lists::data_model& model)
{
   ++model.user->entries;
   if (model.In<sc_fixed_capacity_parallel_lists::scxml>()) {
      ++model.user->entry_root_queries;
   }
}

template<> void sc_fixed_capacity_parallel_lists::state_actions<sc_fixed_capacity_parallel_lists::state_config_a>::exit(
   sc_fixed_capacity_parallel_lists::data_model& model)
{
   ++model.user->exits;
   if (model.In<sc_fixed_capacity_parallel_lists::scxml>()) {
      ++model.user->exit_root_queries;
   }
}

template<> void
sc_fixed_capacity_parallel_lists::state_actions<sc_fixed_capacity_parallel_lists::state_config_b>::enter(
   sc_fixed_capacity_parallel_lists::data_model& model)
{
   ++model.user->entries;
   if (model.In<sc_fixed_capacity_parallel_lists::scxml>()) {
      ++model.user->entry_root_queries;
   }
}

template<> void sc_fixed_capacity_parallel_lists::state_actions<sc_fixed_capacity_parallel_lists::state_config_b>::exit(
   sc_fixed_capacity_parallel_lists::data_model& model)
{
   ++model.user->exits;
   if (model.In<sc_fixed_capacity_parallel_lists::scxml>()) {
      ++model.user->exit_root_queries;
   }
}

int main()
{
   alignas(std::max_align_t) std::byte event_storage[64 * 1024];
   std::pmr::monotonic_buffer_resource event_resource(event_storage, sizeof(event_storage),
                                                       std::pmr::null_memory_resource());
   sc_fixed_capacity_parallel_lists::user_model user;
   const std::size_t allocation_calls_before_construction = ordinary_new_calls;
   sc_fixed_capacity_parallel_lists machine(&user, &event_resource);

    // The generated model still has ordinary strings at construction.
    // Only the post-construction execution path is constrained here.
   const std::size_t construction_new_calls = ordinary_new_calls - allocation_calls_before_construction;
   armed_new_calls = 0;
   allocation_tracking_enabled = true;

   bool configurations_ok = true;
   try {
      machine.init();
      configurations_ok = verify_active_configuration(machine, true);

      constexpr std::size_t switch_pairs = 32;
      for (std::size_t i = 0; i < switch_pairs && configurations_ok; ++i) {
         machine.dispatch(&sc_fixed_capacity_parallel_lists::state::event_to_b);
         configurations_ok = verify_active_configuration(machine, false);
         machine.dispatch(&sc_fixed_capacity_parallel_lists::state::event_to_a);
         configurations_ok = configurations_ok && verify_active_configuration(machine, true);
      }
   }
   catch (...) {
      configurations_ok = false;
   }

   allocation_tracking_enabled = false;
   const std::size_t post_construction_new_calls = armed_new_calls;
   const std::size_t expected_entries = 65;
   const std::size_t expected_exits = 64;
   const bool callbacks_ok = user.entries == expected_entries && user.exits == expected_exits &&
                             user.entry_root_queries == expected_entries &&
                             user.exit_root_queries == expected_exits;

   std::printf("machine: %zu bytes; construction global allocation calls: %zu; post-construction calls: %zu\n",
               sizeof(machine), construction_new_calls, post_construction_new_calls);
   if (!configurations_ok) {
      std::fprintf(stderr, "parallel configuration checks failed\n");
      return 1;
   }
   if (!callbacks_ok) {
      std::fprintf(stderr, "entry/exit In() callback checks failed: "
                           "entries=%zu exits=%zu entry queries=%zu exit queries=%zu\n",
                   user.entries, user.exits, user.entry_root_queries, user.exit_root_queries);
      return 1;
   }
   if (post_construction_new_calls != 0) {
      std::fprintf(stderr, "global operator new/new[] was called after construction\n");
      return 1;
   }
   return 0;
}
