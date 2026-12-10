/* Host callbacks for the ANSI C state machine emitted by uSCXML. */
/* The shared benchmark charts use a null datamodel and event-only transitions;
   executable-content, invoke, and internally raised-event callbacks are not
   implemented by this deliberately small host. */
#ifndef USCXML_C_GENERATED
#error USCXML_C_GENERATED must name the generated uSCXML C source
#endif

#include USCXML_C_GENERATED

#include <ctype.h>
#include <string.h>

static uscxml_ctx benchmark_context;
static const char *benchmark_event;
static int benchmark_event_pending;

static void *benchmark_dequeue_external(const uscxml_ctx *context)
{
    (void)context;
    if (!benchmark_event_pending)
        return NULL;
    benchmark_event_pending = 0;
    return (void *)benchmark_event;
}

static int benchmark_is_matched(const uscxml_ctx *context,
                                const uscxml_transition *transition,
                                const void *event)
{
    const char *descriptors;
    const char *event_name;
    const char *token;
    (void)context;
    if (transition->event == NULL || event == NULL)
        return 0;

    /* uSCXML event descriptors are whitespace-separated names. A name also
       matches dotted descendants; `.*` is the explicit dotted-prefix form. */
    descriptors = transition->event;
    event_name = (const char *)event;
    while (*descriptors != '\0') {
        size_t length;
        size_t event_length;

        while (*descriptors != '\0' && isspace((unsigned char)*descriptors))
            ++descriptors;
        token = descriptors;
        while (*descriptors != '\0' && !isspace((unsigned char)*descriptors))
            ++descriptors;
        length = (size_t)(descriptors - token);
        if (length == 0)
            continue;

        event_length = strlen(event_name);
        if (length == 1 && token[0] == '*')
            return event_length != 0;
        if (length >= 2 && token[length - 2] == '.' && token[length - 1] == '*')
            length -= 2;
        else if (token[length - 1] == '.')
            --length;

        if (length == 0)
            return event_length != 0;
        if (event_length >= length && strncmp(token, event_name, length) == 0 &&
            (event_length == length || event_name[length] == '.'))
            return 1;
    }
    return 0;
}

static int benchmark_run_until_idle(void)
{
    int result;
    do {
        result = uscxml_step(&benchmark_context);
    } while (result == USCXML_ERR_OK);
    return result == USCXML_ERR_IDLE ? 0 : result;
}

int uscxml_c_initialize(void)
{
    memset(&benchmark_context, 0, sizeof(benchmark_context));
    benchmark_context.machine = &USCXML_MACHINE;
    benchmark_context.dequeue_external = benchmark_dequeue_external;
    benchmark_context.is_matched = benchmark_is_matched;
    benchmark_event = NULL;
    benchmark_event_pending = 0;
    return benchmark_run_until_idle();
}

int uscxml_c_dispatch(const char *event)
{
    if (event == NULL || benchmark_event_pending)
        return USCXML_ERR_INVALID_TYPE;
    benchmark_event = event;
    benchmark_event_pending = 1;
    return benchmark_run_until_idle();
}

int uscxml_c_in(const char *state)
{
    USCXML_NR_STATES_TYPE index;
    if (state == NULL)
        return 0;
    for (index = 0; index < benchmark_context.machine->nr_states; ++index) {
        const char *name = benchmark_context.machine->states[index].name;
        if (name != NULL && strcmp(name, state) == 0)
            return BIT_HAS(index, benchmark_context.config) ? 1 : 0;
    }
    return 0;
}
