/** @file esp8266_profile_rules.h
 * @brief Internal immutable rule lookup; registry validation precedes use.
 */
#ifndef ESP8266_PROFILE_RULES_H
#define ESP8266_PROFILE_RULES_H

#include "esp8266.h"

#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
_Static_assert(ESP8266_CMD_COUNT <= UINT16_MAX && ESP8266_AT_TYPE_COUNT <= UINT8_MAX,
               "compact rule keys must fit their declared widths");
#endif

static inline bool esp8266_profile_has_rules(const esp8266_profile_t *profile)
{
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    if (profile->compact_rules) {
        return profile->compact_rule_count != 0u && !profile->rules && !profile->rule_count;
    }
#endif
    return profile->rules != NULL;
}

static inline const esp8266_command_rule_t *esp8266_profile_rule(
    const esp8266_profile_t *profile, esp8266_command_id_t id,
    esp8266_at_command_type_t form)
{
    if (!profile || (unsigned int)id >= (unsigned int)ESP8266_CMD_COUNT ||
        (unsigned int)form >= (unsigned int)ESP8266_AT_TYPE_COUNT) {
        return NULL;
    }
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    if (profile->compact_rules) {
        if (!esp8266_profile_has_rules(profile) || profile->compact_rule_count >
            (size_t)ESP8266_CMD_COUNT * ESP8266_AT_TYPE_COUNT) {
            return NULL;
        }
        /* Lower bound over a strictly sorted, validated immutable table. */
        size_t lo = 0u, hi = profile->compact_rule_count;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2u;
            const esp8266_compact_rule_t *r = &profile->compact_rules[mid];
            if (r->id < (unsigned int)id ||
                (r->id == (unsigned int)id && r->form < (unsigned int)form)) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        if (lo < profile->compact_rule_count) {
            const esp8266_compact_rule_t *r = &profile->compact_rules[lo];
            if (r->id == (unsigned int)id && r->form == (unsigned int)form) {
                return &r->rule;
            }
        }
        return NULL;
    }
#endif
    return profile->rules && (size_t)id < profile->rule_count ?
        &profile->rules[id][form] : NULL;
}

#endif /* ESP8266_PROFILE_RULES_H */
