// LIFETUTOR lift; see lifetutor.h for provenance and the
// preserved quirks (deadline compares, curr_msg_time high word).
#include "lifetutor.h"

#include <stddef.h>

void Tutor_init(Tutor *self, const TutorHooks *hooks) {
    if (hooks) {
        self->hooks = *hooks;
    } else {
        TutorHooks_init(&self->hooks);
    }
    TutorState_init(&self->state);
}
void Tutor_free(Tutor *self) {
    TutorHooks_init(&self->hooks);
    TutorState_init(&self->state);
}


MessageParams message_params(int msg) {
    MessageParams p;
    p.in_range = false;
    p.help_id_a = -1;
    p.help_id_b = -1;
    p.auto_delay = 0;
    p.win_check_id = -1;
    p.normalized_msg = msg;
    if (msg < kFirstMsg || msg > kLastMsg) return p;
    p.in_range = true;
    if (msg == 0x4df) msg = p.normalized_msg = 0x4e0;
    // Help-id A table (local_4 -> DGROUP 0x7504).
    switch (msg) {
        case 0x4b1: p.help_id_a = 0x62e; break;
        case 0x4b3: case 0x4b4: p.help_id_a = 0x5f8; break;
        case 0x4b5: p.help_id_a = 0x5e2; break;
        case 0x4b7: case 0x4c2: case 0x4ca: case 0x4d2:
        case 0x4db: case 0x4df: case 0x4e2:
            p.help_id_a = 0x606; break;  // 0x4df unreachable, kept
        case 0x4b8: p.help_id_a = 0x607; break;
        case 0x4ba: case 0x50e: case 0x53e: p.help_id_a = 0x5ea; break;
        case 0x4bc: case 0x500: p.help_id_a = 0x616; break;
        case 0x4bd: case 0x504: p.help_id_a = 0x600; break;
        case 0x4be: case 0x505: p.help_id_a = 0x602; break;
        case 0x4bf: case 0x4d0: case 0x4ee: p.help_id_a = 0x5e8; break;
        case 0x4c3: p.help_id_a = 0x60c; break;
        case 0x4c5: p.help_id_a = 0x60a; break;
        case 0x4c7: p.help_id_a = 0x608; break;
        case 0x4d1: p.help_id_a = 0x656; break;
        case 0x4d9: p.help_id_a = 100; break;
        case 0x4e5: p.help_id_a = 0x5ee; break;
        case 0x4e6: p.help_id_a = 0x5ec; break;
        case 0x4e8: p.help_id_a = 0x649; break;
        case 0x4e9: case 0x4ea: p.help_id_a = 0x652; break;
        case 0x4ec: p.help_id_a = 0x662; break;
        case 0x4ed: p.help_id_a = 0x666; break;
        case 0x4f3: p.help_id_a = 0x5f6; break;
        case 0x4f8: p.help_id_a = 0x61e; break;
        case 0x4f9: p.help_id_a = 0x62a; break;
        case 0x4fe: case 0x507: p.help_id_a = 0x61c; break;
        case 0x502: p.help_id_a = 0x618; break;
        case 0x506: case 0x50a: case 0x50c: p.help_id_a = 0x604; break;
        case 0x510: p.help_id_a = 0x5f4; break;
        case 0x514: case 0x532: p.help_id_a = 0x5e6; break;
        case 0x529: case 0x52c: case 0x53a: case 0x544:
            p.help_id_a = 0x5f0; break;
        default: p.help_id_a = -1; break;
    }
    // Help-id B (DGROUP 0x7506).
    if (msg == 0x518) p.help_id_b = 0x30e;
    else if (msg == 0x4b6) p.help_id_b = 0x302;
    else if (msg == 0x4c9 || msg == 0x4e7) p.help_id_b = 0x19e;
    else if (msg == 0x530 || msg == 0x533 || msg == 0x535 ||
             msg == 0x537)
        p.help_id_b = 0x229;
    else p.help_id_b = -1;
    // Auto-advance delay table (_gTutorNextMsgDelay).
    switch (msg) {
        case 0x4b0: case 0x4b1: case 0x4b2: case 0x4b7:
        case 0x4bb: case 0x4cc: case 0x4ce: case 0x4d7:
        case 0x4d8: case 0x4da: case 0x4de: case 0x4e4:
        case 0x4e9: case 0x4eb: case 0x4ef: case 0x4f0:
        case 0x4f1: case 0x4f5: case 0x4fc: case 0x4fd:
        case 0x4ff: case 0x501: case 0x503: case 0x509:
        case 0x51a: case 0x51e: case 0x527: case 0x528:
        case 0x52f: case 0x538: case 0x53d: case 0x540:
        case 0x541: case 0x542: case 0x545: case 0x546:
        case 0x548: case 0x54b: case 0x54c: case 0x550:
        case 0x552:
            p.auto_delay = 0x96; break;
        case 0x4d9: case 0x4ee: case 0x4f4: case 0x50f:
        case 0x524: case 0x532: case 0x53b: case 0x549:
        case 0x551:
            p.auto_delay = 400; break;
        case 0x4dd: case 0x4fa: case 0x517: case 0x526:
        case 0x544:
            p.auto_delay = 800; break;
        default: break;
    }
    // Window-active immediate-advance check.
    switch (msg) {
        /* 11:0x0958: 0x100 for these, 0 for the next group */
        case 0x4ba: case 0x4f2: case 0x50e: case 0x54e:
            p.win_check_id = 0x100; break;
        case 0x4bf: case 0x4d0: case 0x4ee: case 0x508:
        case 0x525: case 0x53e:
            p.win_check_id = 0; break;
        default: break;
    }
    return p;
}

void Tutor_show_message(Tutor *self, uint32_t now) {
    MessageParams p = message_params(self->state.curr_msg);
    if (!p.in_range) return;
    self->state.curr_msg = p.normalized_msg;
    self->state.help_id_b = p.help_id_b;
    self->state.help_id_a = p.help_id_a;
    if (self->hooks.pop_up_help_win.fn) self->hooks.pop_up_help_win.fn(self->hooks.pop_up_help_win.ctx,
                                      &self->state);
    if (p.auto_delay > 0) {
        self->state.next_msg_delay = (uint32_t)p.auto_delay;
        self->state.success = true;
        self->state.success_time = now;
    }
    if (p.win_check_id >= 0 && self->hooks.is_window_active.fn &&
        self->hooks.is_window_active.fn(self->hooks.is_window_active.ctx,
                                  p.win_check_id)) {
        self->state.success = true;
        self->state.success_time = now;
        self->state.next_msg_delay = 0;
    }
}

static void tutor_stamp_curr_time(Tutor *self, uint32_t now,
                                  uint32_t deadline_hi) {
    /* 11:0x0256: original resamples _TickCount() after showing and
     * stores the full fresh u32 (no deadline hi word; the earlier
     * quirk reading was a decompiler artefact, s19 hunt6).  The
     * entry `now` is the closest available sample. */
    (void)deadline_hi;
    self->state.curr_msg_time = now;
}

static void tutor_show_dialog_message(Tutor *self, uint32_t now,
                                      uint32_t deadline_hi) {
    if (self->state.sim_speed != 0 && self->hooks.do_command.fn)
        self->hooks.do_command.fn(self->hooks.do_command.ctx, 0);
    self->state.dont_recurse = true;
    if (self->hooks.show_general_dialog.fn)
        self->hooks.show_general_dialog.fn(self->hooks.show_general_dialog.ctx);
    self->state.dont_recurse = false;
    tutor_stamp_curr_time(self, now, deadline_hi);
}

void Tutor_engine(Tutor *self, uint32_t now) {
    TutorState *s = &self->state;
    if (s->curr_msg == kDialogMsg && !s->hilite_word_d0 &&
        !s->hilite_orgot) {
        uint32_t deadline = s->curr_msg_time + 3000;
        if (now <= deadline) return;
        tutor_show_dialog_message(self, now, deadline >> 16);
        Tutor_show_message(self, now);
        return;
    }
    uint32_t deadline_hi;
    if (!s->success) {
        bool any_dialog = s->animal_genome_open ||
                          s->populate_dialog_open ||
                          s->physics_dialog_open ||
                          s->build_world_dialog_open;
        uint32_t delay = any_dialog ? 0x4b0 : 3000;
        uint32_t deadline = s->curr_msg_time + delay;
        if (now <= deadline) return;
        deadline_hi = deadline >> 16;
    } else {
        uint32_t deadline = s->success_time + s->next_msg_delay;
        // Success path low-word compare is strict `<` in the
        // original: wait while now < deadline, advance at ==.
        if (now < deadline) return;
        deadline_hi = deadline >> 16;
        s->success = false;
        ++s->curr_msg;
        if (s->curr_msg == 0x4b3) s->curr_msg = 0x4b5;
        if (s->curr_msg == 0x4df) {
            if (s->animal_genome_open) ++s->curr_msg;
        } else if (s->curr_msg == 0x4f9) {
            ++s->curr_msg;
        }
        if (s->curr_msg > kLastMsg) {
            s->curr_msg = 0;
            if (!s->menu_installed) return;
            if (self->hooks.init_menu.fn) self->hooks.init_menu.fn(self->hooks.init_menu.ctx, 0);
            s->menu_installed = false;
            if (self->hooks.print_menu_bar.fn)
            self->hooks.print_menu_bar.fn(self->hooks.print_menu_bar.ctx);
            s->messages_on = true;
            return;
        }
        if (s->curr_msg == kDialogMsg && !s->hilite_word_d0 &&
            !s->hilite_orgot) {
            tutor_show_dialog_message(self, now, deadline_hi);
            return;
        }
    }
    Tutor_show_message(self, now);
    tutor_stamp_curr_time(self, now, deadline_hi);
}

void Tutor_response(Tutor *self, int msg, uint32_t delay, uint32_t now) {
    if (self->state.curr_msg == msg && !self->state.success) {
        self->state.success = true;
        self->state.success_time = now;
        self->state.next_msg_delay = delay;
    }
}

void Tutor_bag(Tutor *self) {
    if (!self->state.menu_installed) return;
    if (self->hooks.init_menu.fn) self->hooks.init_menu.fn(self->hooks.init_menu.ctx, 0);
    if (self->hooks.print_menu_bar.fn)
            self->hooks.print_menu_bar.fn(self->hooks.print_menu_bar.ctx);
    self->state.menu_installed = false;
    self->state.messages_on = true;
    self->state.curr_msg = 0;
}

void Tutor_part2(Tutor *self, uint32_t now) {
    self->state.curr_msg = kPart2Msg;
    self->state.success = true;
    self->state.curr_msg_time = now;
    self->state.success_time = 0;
    self->state.next_msg_delay = 0;
    Tutor_engine(self, now);
}

void Tutor_show_help(Tutor *self) {
    int saved_msg = self->state.curr_msg;
    int saved_a = self->state.help_id_a, saved_b = self->state.help_id_b;
    self->state.curr_msg = kFirstMsg;
    self->state.help_id_a = self->state.help_id_b = -1;
    if (self->hooks.pop_up_help_win.fn) self->hooks.pop_up_help_win.fn(self->hooks.pop_up_help_win.ctx,
                                      &self->state);
    self->state.curr_msg = saved_msg;
    self->state.help_id_a = saved_a;
    self->state.help_id_b = saved_b;
}

bool Tutor_tutor_menu(Tutor *self, char entry, uint32_t now) {
    if (!self->state.menu_installed) return false;
    switch (entry) {
        case 'a':
            self->state.success_time = 0;
            Tutor_engine(self, now);
            return true;
        case 'b':
            if (self->hooks.tutor_menu_b_window.fn)
                self->hooks.tutor_menu_b_window.fn(
                    self->hooks.tutor_menu_b_window.ctx);
            self->state.curr_msg_time = now;
            return true;
        case 'c':
            self->state.curr_msg = kPart2Msg;
            self->state.success = true;
            self->state.curr_msg_time = now;
            self->state.success_time = 0;
            self->state.next_msg_delay = 0;
            Tutor_engine(self, now);
            return true;
        case 'e': {
            int saved_msg = self->state.curr_msg;
            int saved_a = self->state.help_id_a, saved_b = self->state.help_id_b;
            self->state.curr_msg = kFirstMsg;
            self->state.help_id_a = self->state.help_id_b = -1;
            if (self->hooks.pop_up_help_win.fn) self->hooks.pop_up_help_win.fn(self->hooks.pop_up_help_win.ctx,
                                      &self->state);
            self->state.curr_msg = saved_msg;
            self->state.help_id_a = saved_a;
            self->state.help_id_b = saved_b;
            return true;
        }
        default:
            return false;
    }
}

TutorSetupEffects Tutor_setup(Tutor *self, uint32_t now,
                               bool all_stats_on) {
    TutorSetupEffects fx;
    fx.diversity_animal_down = false;
    fx.animal_sound_on = false;
    fx.sound_on = false;
    fx.update_all_wind = false;
    fx.no_disasters = false;
    fx.erosion_factor = 0;
    fx.plant_num_factor = 0;
    self->state.curr_msg = kSetupMsg;
    self->state.success = true;
    self->state.curr_msg_time = now;
    self->state.success_time = 0;
    self->state.next_msg_delay = 0;
    if (self->hooks.close_window.fn) {
        static const int ids[] = {0x100, 0x700, 0x800, 0xc00,
                                  0xd00, 0xe00, 0xf00, 0x1300};
        for (size_t i = 0; i < sizeof ids / sizeof ids[0]; ++i)
            self->hooks.close_window.fn(self->hooks.close_window.ctx,
                                        ids[i]);
    }
    if (self->hooks.init_common_stuff.fn)
        self->hooks.init_common_stuff.fn(self->hooks.init_common_stuff.ctx);
    if (self->hooks.do_command.fn)
        self->hooks.do_command.fn(self->hooks.do_command.ctx, 0x842);
    fx.diversity_animal_down = false;
    // _snd_CanPlayPCM() is called once per flag in the original.
    fx.animal_sound_on =
        self->hooks.can_play_pcm.fn &&
        self->hooks.can_play_pcm.fn(self->hooks.can_play_pcm.ctx);
    fx.sound_on = self->hooks.can_play_pcm.fn &&
        self->hooks.can_play_pcm.fn(self->hooks.can_play_pcm.ctx);
    if (!all_stats_on && self->hooks.do_command.fn)
        self->hooks.do_command.fn(self->hooks.do_command.ctx, 0x86d);
    self->state.success = true;
    if (self->hooks.do_command.fn)
        self->hooks.do_command.fn(self->hooks.do_command.ctx, 3);
    fx.update_all_wind = true;
    fx.no_disasters = true;
    fx.erosion_factor = 0x1f;
    fx.plant_num_factor = 0x1f;
    self->state.messages_on = false;
    return fx;
}


/* ---- Session 13: help/tutor presentation bodies ----------------- */

TutorPopUpHelpPlan tutor_pop_up_help_plan(const TutorState *state,
                                          int text_rect_left,
                                          int text_rect_right) {
    TutorPopUpHelpPlan plan;
    plan.window_id = 0x2500;
    plan.text_object_id = 0x2501;
    plan.image_object_id = 0x2502;
    plan.msgnum_object_id = 0x2505;
    plan.record_id = state->curr_msg;
    plan.record_type = 10;
    plan.msgnum_visible = state->show_msg_nums;
    plan.msgnum_value = state->curr_msg;
    plan.text_width = text_rect_right - text_rect_left;
    plan.height_arg[0] = 0;
    plan.height_arg[1] = 0;
    plan.height_arg[2] = plan.text_width;
    plan.height_arg[3] = 4;
    plan.height_arg[4] = 4;
    plan.continue_event_id = 0xfa0d;
    return plan;
}

bool tutor_pop_up_help_event_continues(int event_id) {
    /* 11:0x0499: exit on 0x2500, exit on != 0xfa0d, and the
     * 0xfa1b comparison after that is unreachable as an exit. */
    return event_id == 0xfa0d;
}

TutorDrawWindowPlan tutor_draw_window_plan(const TutorState *state,
                                           int flags) {
    TutorDrawWindowPlan plan;
    plan.draw = (flags & 2) != 0;
    plan.font_id = 4;
    plan.restore_font_id = 0;
    plan.text_record_id = state->curr_msg;
    plan.text_object_id = 0x2501;
    plan.draw_bitmap = plan.draw && state->help_id_a != -1;
    plan.bitmap_id = state->help_id_a;
    plan.draw_tile = plan.draw && state->help_id_b != -1;
    plan.tile_id = state->help_id_b;
    plan.image_object_id = 0x2502;
    return plan;
}

int Tutor_test_tutorial(Tutor *self, uint32_t now,
                        const TutorBoolHook *command_key) {
    const int saved_msg = self->state.curr_msg;
    int shown = 0;
    for (int msg = kFirstMsg; msg <= kLastMsg; ++msg) {
        self->state.curr_msg = msg;
        Tutor_show_message(self, now);
        ++shown;
        const bool held = (command_key && command_key->fn)
                              ? command_key->fn(command_key->ctx)
                              : self->state.command_key;
        if (held) break;
    }
    self->state.curr_msg = saved_msg;
    return shown;
}

TutorMenuHelpPlan tutor_menu_help_plan(uint16_t param,
                                       bool tutor_menu_installed,
                                       uint16_t word_440c) {
    TutorMenuHelpPlan plan;
    plan.winhelp_command = 1;
    if (word_440c != 0) {
        const uint16_t remapped = (uint16_t)(((param & 0x000fu) << 4) |
                                             (param & 0x00f0u));
        plan.context_id = (uint16_t)(remapped | word_440c | 0xf800u);
        plan.branch = TutorMenuHelp_Remapped;
    } else if (tutor_menu_installed) {
        plan.context_id = (uint16_t)(param + 0x10u);
        plan.branch = TutorMenuHelp_TutorOffset;
    } else {
        plan.context_id = param;
        plan.branch = TutorMenuHelp_Plain;
    }
    return plan;
}

TutorHelpKeyResult tutor_help_key_down(int mode, int key,
                                       bool shift_down) {
    TutorHelpKeyResult result;
    result.mode = mode;
    result.handled = false;
    result.action = TutorHelpKey_NotHandled;
    result.winhelp_command = 0;
    if (key == 0x70) { /* F1 */
        if (!shift_down) {
            result.handled = true;
            result.action = TutorHelpKey_WinHelpContents;
            result.winhelp_command = 3;
            return result;
        }
        result.mode = (mode == 0) ? 1 : 0; /* DAT=(DAT==0) */
        result.handled = true;
        result.action = result.mode != 0
                            ? TutorHelpKey_SetHelpCursor
                            : TutorHelpKey_SetClassCursor;
        return result;
    }
    if (key == 0x1b && mode != 0) { /* Escape leaves help mode */
        result.mode = 0;
        result.handled = true;
        result.action = TutorHelpKey_SetClassCursor;
        return result;
    }
    if (key == 0x2e) { /* toggles cursor, returns not-handled */
        result.mode = (mode == 0) ? 1 : 0; /* DAT=(DAT==0) */
        result.action = result.mode != 0
                            ? TutorHelpKey_SetHelpCursor
                            : TutorHelpKey_SetClassCursor;
        return result;
    }
    return result;
}

TutorHelpFileChoice tutor_help_file_choice(int version_major,
                                           int version_minor) {
    if (version_minor == 0 && version_major <= 3)
        return TutorHelpFile_30;
    return TutorHelpFile_31;
}

bool tutor_help_path_needs_separator(const char *cwd) {
    if (!cwd || cwd[0] == '\0') return true;
    size_t len = 0;
    while (cwd[len] != '\0') ++len;
    return cwd[len - 1] != '\\';
}
