#ifndef ND_SEVEN_CUSTOMIZER_H
#define ND_SEVEN_CUSTOMIZER_H

#include <nd/mob_dna.h>

/*
 * Live local-player Character Customizer state bridge.
 * Pure C, zero server/XY dependencies; mutates the local player's live-preview
 * DNA routed through ND_MOB_ACT_CUSTOM_PREVIEW (single mutable VBO slot).
 */

int   nd_seven_customizer_is_active(void);
void  nd_seven_customizer_ensure_init(void);
const creature_dna_t   *nd_seven_customizer_dna(void);
const creature_state_t *nd_seven_customizer_state(void);
creature_dna_t         *nd_seven_customizer_dna_mut(void);
creature_state_t       *nd_seven_customizer_state_mut(void);
void  nd_seven_customizer_select_preset(int form);
void  nd_seven_customizer_reset_preset(void);
void  nd_seven_customizer_randomize_face(void);
void  nd_seven_customizer_mark_dirty(void);

#endif /* ND_SEVEN_CUSTOMIZER_H */
