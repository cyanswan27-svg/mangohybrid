#include "mango/layout/scroll.h"
#include "mango/common/server.h"
#include "mango/common/util.h"
#include "mango/layout/arrange.h"
#include "mango/manage/client.h"
#include "mango/manage/monitor.h"

static struct ScrollerStackNode *
find_scroller_stack_head(struct TagScrollerState *st, Client *c) {
	struct ScrollerStackNode *node = find_scroller_node(st, c);
	if (!node)
		return NULL;
	while (node->prev_in_stack)
		node = node->prev_in_stack;
	return node;
}

static struct ScrollerStackNode *
find_scroller_focus_root(Monitor *m, struct TagScrollerState *st) {
	struct ScrollerStackNode *root = NULL;

	if (m->sel && ISSCROLLTILED(m->sel)) {
		root = find_scroller_stack_head(st, m->sel);
		if (root)
			return root;
	}
	if (m->prevsel && ISSCROLLTILED(m->prevsel)) {
		root = find_scroller_stack_head(st, m->prevsel);
		if (root)
			return root;
	}
	return st ? st->all_first : NULL;
}

void hybrid(Monitor *m) {
	uint32_t tag = get_mon_curtag(m);
	struct TagScrollerState *st = ensure_scroller_state(m, tag);
	Client *c = NULL;
	float scroller_default_proportion_single =
		m->pertag->scroller_default_proportion_single[tag];
	int32_t scroller_ignore_proportion_single =
		m->pertag->scroller_ignore_proportion_single[tag];

	/* Counts visible tiled stack heads. */
	int32_t n_heads = 0;
	wl_list_for_each(c, &server.clients, link) {
		if (VISIBLEON(c, m) && ISSCROLLTILED(c)) {
			struct ScrollerStackNode *node = find_scroller_node(st, c);
			if (node && !node->prev_in_stack)
				n_heads++;
		}
	}

	if (n_heads == 0) {
		sync_scroller_state_to_clients(m, tag);
		return;
	}

	/* Collects all stack heads in global client list order to keep the visual
	 * order correct. */
	struct ScrollerStackNode **heads = calloc(n_heads, sizeof(*heads));
	if (!heads) {
		sync_scroller_state_to_clients(m, tag);
		return;
	}
	int32_t head_idx = 0;
	wl_list_for_each(c, &server.clients, link) {
		if (VISIBLEON(c, m) && ISSCROLLTILED(c)) {
			struct ScrollerStackNode *node = find_scroller_node(st, c);
			if (node && !node->prev_in_stack) {
				bool already = false;
				for (int k = 0; k < head_idx; k++) {
					if (heads[k] == node) {
						already = true;
						break;
					}
				}
				if (!already)
					heads[head_idx++] = node;
			}
		}
	}
	n_heads = head_idx;

	m->visible_scroll_tiling_clients = n_heads;

	int32_t cur_gappih = server.enable_gaps ? m->gappih : 0;
	int32_t cur_gappoh = server.enable_gaps ? m->gappoh : 0;
	int32_t cur_gappov = server.enable_gaps ? m->gappov : 0;
	int32_t cur_gappiv = server.enable_gaps ? m->gappiv : 0;
	if (config.smartgaps && n_heads == 1) {
		cur_gappih = cur_gappoh = cur_gappov = 0;
	}
	int32_t max_client_width =
		m->w.width - 2 * config.scroller_structs - cur_gappih;

	/* Single-client special case. */
	if (n_heads == 1 && !scroller_ignore_proportion_single &&
		!heads[0]->client->isfullscreen &&
		!heads[0]->client->ismaximizescreen) {
		struct ScrollerStackNode *head = heads[0];
		float single_proportion = 1.0f; 
		struct wlr_box target_geom;
		target_geom.height = m->w.height - 2 * cur_gappov;
		target_geom.width = (m->w.width - 2 * cur_gappoh) * single_proportion;
		target_geom.x = m->w.x + (m->w.width - target_geom.width) / 2;
		target_geom.y = m->w.y + (m->w.height - target_geom.height) / 2;
		scroller_arrange_stack_node(head, target_geom, cur_gappiv);
		sync_scroller_state_to_clients(m, tag);
		free(heads);
		return;
	}

	struct ScrollerStackNode *root_node = find_scroller_focus_root(m, st);
	if (!root_node) {
		sync_scroller_state_to_clients(m, tag);
		free(heads);
		return;
	}

	int32_t focus_index = -1;
	for (int i = 0; i < n_heads; i++) {
		if (heads[i] == root_node) {
			focus_index = i;
			break;
		}
	}
	if (focus_index < 0) {
		sync_scroller_state_to_clients(m, tag);
		free(heads);
		return;
	}

    if (n_heads == 2) {
		int32_t half_w = (m->w.width - 2 * cur_gappoh - cur_gappih) / 2;
		int32_t full_h = m->w.height - 2 * cur_gappov;

		struct wlr_box left_box = {
			.x = m->w.x + cur_gappoh,
			.y = m->w.y + cur_gappov,
			.width = half_w,
			.height = full_h,
		};
		struct wlr_box right_box = {
			.x = left_box.x + half_w + cur_gappih,
			.y = m->w.y + cur_gappov,
			.width = half_w,
			.height = full_h,
		};

		scroller_arrange_stack_node(heads[0], left_box, cur_gappiv);
		scroller_arrange_stack_node(heads[1], right_box, cur_gappiv);
	} else if (n_heads == 3) {
		int32_t half_w = (m->w.width - 2 * cur_gappoh - cur_gappih) / 2;
		int32_t full_h = m->w.height - 2 * cur_gappov;
		int32_t half_h = (full_h - cur_gappiv) / 2;

		/* Window 1: top-left 1/4 */
		struct wlr_box w1_box = {
			.x = m->w.x + cur_gappoh,
			.y = m->w.y + cur_gappov,
			.width = half_w,
			.height = half_h,
		};
		/* Window 2: bottom-left 1/4 (under Window 1) */
		struct wlr_box w2_box = {
			.x = m->w.x + cur_gappoh,
			.y = w1_box.y + half_h + cur_gappiv,
			.width = half_w,
			.height = half_h,
		};
		/* Window 3: full right 1/2 */
		struct wlr_box w3_box = {
			.x = w1_box.x + half_w + cur_gappih,
			.y = m->w.y + cur_gappov,
			.width = half_w,
			.height = full_h,
		};
		scroller_arrange_stack_node(heads[0], w1_box, cur_gappiv);
		scroller_arrange_stack_node(heads[1], w2_box, cur_gappiv);
		scroller_arrange_stack_node(heads[2], w3_box, cur_gappiv);
	} else if (n_heads == 4) {
		int32_t half_w = (m->w.width - 2 * cur_gappoh - cur_gappih) / 2;
		int32_t full_h = m->w.height - 2 * cur_gappov;
		int32_t half_h = (full_h - cur_gappiv) / 2;

		/* Window 1: top-left 1/4 */
		struct wlr_box w1_box = {
			.x = m->w.x + cur_gappoh,
			.y = m->w.y + cur_gappov,
			.width = half_w,
			.height = half_h,
		};
		/* Window 2: bottom-left 1/4 */
		struct wlr_box w2_box = {
			.x = m->w.x + cur_gappoh,
			.y = w1_box.y + half_h + cur_gappiv,
			.width = half_w,
			.height = half_h,
		};
		/* Window 3: top-right 1/4 */
		struct wlr_box w3_box = {
			.x = w1_box.x + half_w + cur_gappih,
			.y = m->w.y + cur_gappov,
			.width = half_w,
			.height = half_h,
		};
		/* Window 4: bottom-right 1/4 */
		struct wlr_box w4_box = {
			.x = w1_box.x + half_w + cur_gappih,
			.y = w1_box.y + half_h + cur_gappiv,
			.width = half_w,
			.height = half_h,
		};

		scroller_arrange_stack_node(heads[0], w1_box, cur_gappiv);
		scroller_arrange_stack_node(heads[1], w2_box, cur_gappiv);
		scroller_arrange_stack_node(heads[2], w3_box, cur_gappiv);
		scroller_arrange_stack_node(heads[3], w4_box, cur_gappiv);
	} else {
		/* Sliding 2-row conveyor belt: each column holds 2 stacked windows. */
		int32_t half_w = (m->w.width - 2 * cur_gappoh - cur_gappih) / 2;
		int32_t full_h = m->w.height - 2 * cur_gappov;
		int32_t half_h = (full_h - cur_gappiv) / 2;
		int32_t col_step = half_w + cur_gappih;

		int32_t n_cols = (n_heads + 1) / 2;
		int32_t focus_col = focus_index / 2;

		/* Pick the leftmost visible column so focus_col is always on screen:
		 * if focus_col == 0 -> left_col = 0 (shows cols 0 & 1)
		 * if focus_col >= 1 -> left_col = focus_col - 1 (shows focus_col on right, previous col on left) */
		int32_t left_col = focus_col > 0 ? focus_col - 1 : 0;
		if (left_col > n_cols - 2)
			left_col = n_cols - 2;

		for (int i = 0; i < n_heads; i++) {
			int32_t col = i / 2;
			int32_t row = i % 2; /* 0 = top, 1 = bottom */

			/* If this is the very last window and it's alone in its column, stretch full height */
			bool solo_in_col = (row == 0 && i == n_heads - 1);

			struct wlr_box box = {
				.x = m->w.x + cur_gappoh + (col - left_col) * col_step,
				.y = m->w.y + cur_gappov + (row == 1 ? half_h + cur_gappiv : 0),
				.width = half_w,
				.height = solo_in_col ? full_h : half_h,
			};

			scroller_arrange_stack_node(heads[i], box, cur_gappiv);
		}
	}

	




	sync_scroller_state_to_clients(m, tag);
	free(heads);
}

