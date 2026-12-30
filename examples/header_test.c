/* Spruce header test: exercises the DEFAULT header bar (spruce_app installs
 * it automatically because this app builds no sp_header_create() bar of its
 * own and is not compiled with SPRUCE_NO_DEFAULT_HEADER).
 *
 * What to try:
 *   - drag an empty part of the header  -> window moves
 *   - double-click the header           -> maximize / restore
 *   - the -, [] and X buttons           -> minimize / maximize / close
 *   - "Rename window"                   -> header title follows the new title
 *   - "Quit"                            -> closes via sp_window_request_close()
 * The status line polls sp_window_is_maximized() / sp_window_get_title() so
 * you can see the state the header buttons produce.
 */
#include <spruce/spruce.h>

#include <stdio.h>

static SpWindow *g_window;
static SpUi *g_ui;
static SpNode *g_status;
static int g_renames;
static const char *const k_titles[] = {"Spruce Header Test", "Renamed (1)", "Renamed (2)"};
static const int k_title_count = 3;

static void on_rename(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    g_renames++;
    sp_window_set_title(g_window, k_titles[g_renames % k_title_count]);
}

static void on_quit(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    sp_window_request_close(g_window);
}

/* Runs once per rendered frame; any header interaction schedules a frame, so
 * the status line reflects the maximize state right after a double-click. */
static void on_frame(SpUi *ui, void *ud) {
    (void)ui;
    (void)ud;
    if (!g_status)
        return;
    char buf[192];
    snprintf(buf, sizeof(buf), "title: \"%s\"   maximized: %s   renames: %d",
             sp_window_get_title(g_window),
             sp_window_is_maximized(g_window) ? "yes" : "no", g_renames);
    sp_label_set_text(g_status, buf);
}

static void build_ui(SpUi *ui) {
    SpTheme *th = sp_ui_theme(ui);
    SpNode *root = sp_ui_root(ui);
    sp_node_set_padding(root, 24, 20, 24, 20);
    sp_node_set_gap(root, 14);
    sp_node_set_align(root, SP_ALIGN_STRETCH);

    SpNode *panel = sp_panel_create(root);
    sp_node_set_grow(panel, 1.0f);
    sp_node_set_padding_all(panel, 16);
    sp_node_set_gap(panel, 10);
    sp_node_set_align(panel, SP_ALIGN_STRETCH);

    SpNode *head = sp_label_create(panel, "DEFAULT HEADER TEST");
    sp_label_set_font(head, th->font_bold);
    sp_label_set_color(head, th->text_muted);

    SpNode *help = sp_label_create(
        panel,
        "The bar above is drawn by spruce itself (no app code). Drag it to "
        "move the window, double-click it to maximize, use the buttons on the "
        "right to minimize / maximize / close.");
    sp_label_set_color(help, th->text_muted);

    g_status = sp_label_create(panel, "title: \"\"   maximized: no   renames: 0");
    sp_label_set_font(g_status, th->font_mono);

    SpNode *row = sp_row_create(panel);
    sp_node_set_gap(row, 10);
    sp_node_set_align(row, SP_ALIGN_CENTER);

    SpNode *rename = sp_button_create(row, "Rename window");
    sp_button_set_variant(rename, SP_BUTTON_PRIMARY);
    sp_signal_connect(rename, SP_SIGNAL_PRESSED, on_rename, NULL, NULL);

    SpNode *quit = sp_button_create(row, "Quit");
    sp_signal_connect(quit, SP_SIGNAL_PRESSED, on_quit, NULL, NULL);
}

int main(void) {
    SpAppDesc desc = {.title = "Spruce Header Test", .width = 760, .height = 420};
    SpApp *app = sp_app_create(&desc, NULL, 0);
    if (!app)
        return 1;

    g_window = sp_app_window(app);
    g_ui = sp_app_ui(app);
    build_ui(g_ui);

    sp_app_run(app, on_frame, NULL);
    sp_app_destroy(app);
    return 0;
}
