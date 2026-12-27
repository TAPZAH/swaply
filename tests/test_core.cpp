#include "app_profiles.h"
#include "hotkey.h"
#include "json.h"
#include "layout_detector.h"
#include "rules.h"
#include "text_tracker.h"
#include "translator.h"
#include "triggers.h"
#include "updater.h"

#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

namespace {

int g_failed = 0;

void expect(bool ok, const char* name) {
    if (!ok) {
        std::cerr << "FAIL " << name << '\n';
        ++g_failed;
        return;
    }
    std::cout << "OK   " << name << '\n';
}

void expect_eq(std::wstring_view actual, std::wstring_view wanted, const char* name) {
    if (actual != wanted) {
        std::cerr << "FAIL " << name << '\n';
        ++g_failed;
        return;
    }
    std::cout << "OK   " << name << '\n';
}

HookManager::KeyEvent key_event(UINT vk, HKL layout) {
    HookManager::KeyEvent event{};
    event.wparam = WM_KEYDOWN;
    event.info.vkCode = vk;
    event.target_window = reinterpret_cast<HWND>(static_cast<uintptr_t>(0x100));
    event.target_thread = GetCurrentThreadId();
    event.layout = layout;
    return event;
}

}  // namespace

int main() {
    LayoutDetector::load_bundled_dictionaries();

    expect_eq(Translator::convert(L"ghbdtn"), L"привет", "en_keys_to_ru_privet");
    expect_eq(Translator::convert(L"руддщ"), L"hello", "ru_keys_to_en_hello");
    expect_eq(Translator::convert(L"Ghbdtn"), L"Привет", "preserve_case");
    expect_eq(Translator::convert(L"123"), L"123", "digits_unchanged");

    expect(Translator::char_from_vk('G', false, false, Translator::Layout::En) == L'g', "vk_g_en");
    expect(Translator::char_from_vk('G', false, false, Translator::Layout::Ru) == L'п', "vk_g_ru");
    expect(Translator::char_from_vk('J', false, false, Translator::Layout::En) == L'j', "vk_j_en");
    expect(Translator::char_from_vk('J', false, false, Translator::Layout::Ru) == L'о', "vk_j_ru");
    expect(Translator::opposite(Translator::Layout::En) == Translator::Layout::Ru, "opposite");

    const auto key_ru_p = Translator::key_from_char(L'п', Translator::Layout::Ru);
    expect(key_ru_p.has_value() && key_ru_p->vk == 'G' && !key_ru_p->shift, "key_from_char_ru_p");
    const auto key_ru_P = Translator::key_from_char(L'П', Translator::Layout::Ru);
    expect(key_ru_P.has_value() && key_ru_P->vk == 'G' && key_ru_P->shift, "key_from_char_ru_P");
    const auto key_en_g = Translator::key_from_char(L'g', Translator::Layout::En);
    expect(key_en_g.has_value() && key_en_g->vk == 'G' && !key_en_g->shift, "key_from_char_en_g");
    const auto key_ru_p_caps = Translator::key_from_char(L'п', Translator::Layout::Ru, true);
    expect(key_ru_p_caps.has_value() && key_ru_p_caps->vk == 'G' && key_ru_p_caps->shift,
           "key_from_char_ru_p_caps_on");
    const auto key_ru_upper_p_caps = Translator::key_from_char(L'П', Translator::Layout::Ru, true);
    expect(key_ru_upper_p_caps.has_value() && key_ru_upper_p_caps->vk == 'G' && !key_ru_upper_p_caps->shift,
           "key_from_char_ru_upper_p_caps_on");

    expect(LayoutDetector::should_switch(L"ghbdtn", L"привет", Translator::Layout::En), "auto_ru_word");
    expect(LayoutDetector::should_switch(L"zhksr", L"ярлык", Translator::Layout::En), "auto_ru_yarlyk");
    expect(LayoutDetector::should_switch_early(L"zhksr", L"ярлык", Translator::Layout::En), "early_ru_yarlyk");
    expect(LayoutDetector::should_switch(L"zhksrb", L"ярлыки", Translator::Layout::En), "auto_ru_yarlyki");
    expect(LayoutDetector::should_switch(L"ccskrf", L"ссылка", Translator::Layout::En), "auto_ru_ssylka");
    expect(LayoutDetector::should_switch(L"yfcnhjqrf", L"настройка", Translator::Layout::En), "auto_ru_nastroyka");
    expect(LayoutDetector::should_switch(L"htdbpbz", L"ревизия", Translator::Layout::En), "auto_ru_reviziya");
    expect(LayoutDetector::should_switch(L",hfepth", L"браузер", Translator::Layout::En), "auto_ru_brauzer");
    expect(LayoutDetector::should_switch(L"to`", L"ещё", Translator::Layout::En), "auto_ru_eshche");
    expect(LayoutDetector::should_switch_early(L"to`", L"ещё", Translator::Layout::En),
           "early_ru_eshche");
    expect(LayoutDetector::should_switch(L"tot", L"еще", Translator::Layout::En),
           "auto_ru_eshche_no_yo");
    expect(!LayoutDetector::should_switch(L"here", L"руку", Translator::Layout::En),
           "rank_keep_common_en_here");
    expect(!LayoutDetector::should_switch(L"herb", L"руки", Translator::Layout::En),
           "rank_keep_rare_en_herb");
    expect(LayoutDetector::should_switch(L";l`im", L"ждёшь", Translator::Layout::En),
           "auto_ru_zhdyosh");
    expect(LayoutDetector::should_switch(L"he;m`", L"ружьё", Translator::Layout::En),
           "auto_ru_ruzhyo");
    expect(LayoutDetector::should_switch(L"ex`,e", L"учёбу", Translator::Layout::En),
           "auto_ru_uchyobu");
    expect(LayoutDetector::should_switch(L"le[t", L"духе", Translator::Layout::En),
           "sym_known_core_dukhe");
    expect(!LayoutDetector::should_switch(L"`code`", L"ёсщвуё", Translator::Layout::En),
           "sym_markdown_code_kept");
    expect(!LayoutDetector::should_switch(L"`to`", L"ёещё", Translator::Layout::En),
           "sym_markdown_to_kept");
    expect(!LayoutDetector::should_switch(L"it>", Translator::convert(L"it>"), Translator::Layout::En),
           "sym_shifted_upper_kept");
    expect(!LayoutDetector::should_switch(L"here:", Translator::convert(L"here:"), Translator::Layout::En),
           "sym_colon_label_kept");
    expect(!LayoutDetector::should_switch(L"her`", Translator::convert(L"her`"), Translator::Layout::En),
           "sym_pseudo_yo_kept");
    expect(!LayoutDetector::should_switch(L"to~", Translator::convert(L"to~"), Translator::Layout::En),
           "sym_shifted_yo_kept");
    expect(LayoutDetector::should_switch(L"r'ib", L"кэши", Translator::Layout::En),
           "auto_ru_keshi");
    expect(LayoutDetector::should_switch_early(L"r'ib", L"кэши", Translator::Layout::En),
           "early_ru_keshi");
    expect(!LayoutDetector::should_switch(L"кэши", Translator::convert(L"кэши"), Translator::Layout::Ru),
           "keep_ru_keshi");
    expect(!LayoutDetector::should_switch_early(L"кэши", Translator::convert(L"кэши"), Translator::Layout::Ru),
           "keep_ru_keshi_early");
    expect(!LayoutDetector::should_switch(L"кэша", Translator::convert(L"кэша"), Translator::Layout::Ru),
           "keep_ru_kesha");
    expect(!LayoutDetector::should_switch(L"кэширование", Translator::convert(L"кэширование"),
                                          Translator::Layout::Ru),
           "keep_ru_keshirovanie");
    expect(!LayoutDetector::should_switch(L"don't", Translator::convert(L"don't"), Translator::Layout::En),
           "sym_apostrophe_dont_kept");
    expect(!LayoutDetector::should_switch(L"it's", Translator::convert(L"it's"), Translator::Layout::En),
           "sym_apostrophe_its_kept");
    expect(LayoutDetector::should_switch(L"руддщ", L"hello", Translator::Layout::Ru), "auto_en_word");
    expect(!LayoutDetector::should_switch(L"hello", L"руддщ", Translator::Layout::En), "keep_known_en");
    expect(!LayoutDetector::should_switch(L"привет", L"ghbdtn", Translator::Layout::Ru), "keep_known_ru");
    expect(!LayoutDetector::should_switch(L"zzqxx", L"яяйчч", Translator::Layout::En), "unknown_both");
    expect(!LayoutDetector::should_switch(L"user@site.com", L"гыук2ышеу0сщь", Translator::Layout::En), "skip_email");
    expect(LayoutDetector::is_technical_token(L"https://example.com"), "url_is_technical");
    expect(!LayoutDetector::is_technical_token(L"привет"), "word_not_technical");

    LayoutDetector::set_user_words({"wxneur"}, {"мояфирма"});
    expect(LayoutDetector::should_switch(L"цчтугк", L"wxneur", Translator::Layout::Ru), "user_en_word");

    expect(!LayoutDetector::should_switch(L"xneur", L"чтугк", Translator::Layout::En), "exception_xneur");
    expect(!LayoutDetector::should_switch(L"wwwtest", L"цццеуые", Translator::Layout::En), "exception_www");
    expect(LayoutDetector::should_switch(L"чтугк", L"xneur", Translator::Layout::Ru), "exception_converted_xneur");
    expect(LayoutDetector::is_exception_word(L"httpabc", Translator::Layout::En), "http_is_exception");
    expect(!LayoutDetector::should_switch(L"fqfzjx", L"айаяоч", Translator::Layout::En),
           "proto_gibberish_kept");

    expect_eq(Translator::convert(L"j,yjdb"), L"обнови", "en_j_to_ru_o");
    expect_eq(Translator::convert(L"jib,rf"), L"ошибка", "en_jib_to_oshibka");
    expect_eq(Translator::convert(L"ошибка"), L"jib,rf", "ru_oshibka_to_en");
    expect_eq(Translator::convert(L"xnj-nj"), L"что-то", "en_xnj_nj_to_chto_to");
    expect(LayoutDetector::should_switch(L"jlby", L"один", Translator::Layout::En), "en_j_as_ru_o");
    expect(LayoutDetector::should_switch(L"xnj-nj", L"что-то", Translator::Layout::En), "hyphen_chto_to");
    expect(LayoutDetector::should_switch(L"jib,rf", L"ошибка", Translator::Layout::En), "comma_oshibka");
    expect(LayoutDetector::should_switch(L"htfkbpjdfyf", L"реализована", Translator::Layout::En),
           "inflected_realizovana");
    expect(!LayoutDetector::should_switch(L"well-known", Translator::convert(L"well-known"), Translator::Layout::En),
           "keep_hyphen_en");
    expect_eq(Translator::convert(L"yfghbvth"), L"например", "en_keys_to_ru_naprimer");
    expect(LayoutDetector::should_switch(L"cltkfq", L"сделай", Translator::Layout::En), "dict_sdelay");
    expect(LayoutDetector::should_switch(L"yfghbvth", L"например", Translator::Layout::En), "dict_naprimer");
    expect(LayoutDetector::should_switch(L"clt", L"сде", Translator::Layout::En), "prefix_sde");
    expect(LayoutDetector::should_switch(L"yfg", L"нап", Translator::Layout::En), "prefix_nap");
    expect(!LayoutDetector::should_switch(L"hel", L"руд", Translator::Layout::En), "keep_en_prefix_hel");
    expect(!LayoutDetector::should_switch(L"сделай", L"cltkfq", Translator::Layout::Ru), "keep_sdelay_ru");
    expect(!LayoutDetector::should_switch(L"например", L"yfghbvth", Translator::Layout::Ru), "keep_naprimer_ru");

    LayoutDetector::set_exceptions({"brandword"});
    expect(!LayoutDetector::should_switch(L"brandword", L"икфтвцщкв", Translator::Layout::En), "user_exception");

    const Hotkey pause = Hotkey::parse("Pause");
    expect(pause.vk == VK_PAUSE && !pause.ctrl && !pause.alt, "parse_pause");
    const Hotkey ctrl_pause = Hotkey::parse("Ctrl+Pause");
    expect(ctrl_pause.vk == VK_PAUSE && ctrl_pause.ctrl && !ctrl_pause.alt, "parse_ctrl_pause");
    const Hotkey legacy_ctrl_pause = Hotkey::parse("Ctrl Pause");
    expect(legacy_ctrl_pause.pack() == ctrl_pause.pack(), "parse_legacy_ctrl_pause");
    const Hotkey alt_f12 = Hotkey::parse("Alt+F12");
    expect(alt_f12.vk == VK_F12 && alt_f12.alt && !alt_f12.ctrl, "parse_alt_f12");
    expect(ctrl_pause.matches(VK_CANCEL, true, false, false, false), "pause_cancel_alias");
    expect(ctrl_pause.to_string() == "Ctrl+Pause", "format_ctrl_pause");
    const Hotkey shift_pause = Hotkey::parse("Shift+Pause");
    expect(shift_pause.vk == VK_PAUSE && shift_pause.shift && !shift_pause.ctrl, "parse_shift_pause");
    expect(shift_pause.to_string() == "Shift+Pause", "format_shift_pause");
    expect(Hotkey::key_name(VK_PAUSE) == L"Pause", "key_name_pause");
    expect(Hotkey::key_name('A') == L"A", "key_name_a");
    for (const UINT vk : {VK_SCROLL, VK_CAPITAL, VK_PRIOR, VK_NEXT, VK_SNAPSHOT}) {
        const Hotkey original{vk, true, false, true, false};
        const Hotkey round_trip = Hotkey::parse(original.to_string());
        expect(round_trip.pack() == original.pack(), "hotkey_multiword_round_trip");
    }

    AppConfig tracker_config{};
    tracker_config.auto_switch = false;
    tracker_config.ignore_password_fields = false;
    TextTracker tracker(tracker_config);
    const HKL en = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    const HKL ru = LoadKeyboardLayoutW(L"00000419", KLF_NOTELLSHELL);
    const UINT sdelay_keys[] = {'C', 'L', 'T', 'K', 'F', 'Q'};
    for (std::size_t i = 0; i < std::size(sdelay_keys); ++i) {
        static_cast<void>(tracker.on_key(key_event(sdelay_keys[i], i < 2 ? ru : en)));
    }
    expect(tracker.source_layout() == Translator::Layout::En, "source_layout_majority");
    expect_eq(tracker.converted_word(), L"сделай", "mixed_layout_converts_uniformly");

    AppConfig auto_config{};
    auto_config.auto_switch = true;
    auto_config.ignore_password_fields = false;
    TextTracker auto_tracker(auto_config);
    expect(auto_tracker.on_key(key_event('C', en)) == TextTracker::Action::DiscardUndo, "early_c_waits");
    expect(auto_tracker.on_key(key_event('L', en)) == TextTracker::Action::DiscardUndo, "early_cl_waits");
    // "clt"/"сде" now fires early through the curated trigger prefix.
    expect(auto_tracker.on_key(key_event('T', en)) == TextTracker::Action::AutoConvert, "early_clt_trigger");
    expect_eq(auto_tracker.current_word(), L"clt", "early_clt_word_kept");
    expect_eq(auto_tracker.converted_word(), L"сде", "early_clt_converted");
    expect(auto_tracker.plan_auto(true).switch_layout, "early_clt_plan");

    TextTracker keep_tracker(auto_config);
    expect(keep_tracker.on_key(key_event('H', en)) == TextTracker::Action::DiscardUndo, "keep_en_h");
    expect(keep_tracker.on_key(key_event('E', en)) == TextTracker::Action::DiscardUndo, "keep_en_he");
    expect(keep_tracker.on_key(key_event('L', en)) == TextTracker::Action::DiscardUndo, "keep_en_hel");
    expect(keep_tracker.on_key(key_event('L', en)) == TextTracker::Action::DiscardUndo, "keep_en_hell");
    expect(keep_tracker.on_key(key_event('O', en)) == TextTracker::Action::DiscardUndo, "keep_en_hello");

    TextTracker hyphen_tracker(auto_config);
    expect(hyphen_tracker.on_key(key_event('X', en)) == TextTracker::Action::DiscardUndo, "hyphen_x");
    expect(hyphen_tracker.on_key(key_event('N', en)) == TextTracker::Action::DiscardUndo, "hyphen_xn");
    expect(hyphen_tracker.on_key(key_event('J', en)) == TextTracker::Action::AutoConvert,
           "hyphen_xnj_converts_early");

    TextTracker eshche_tracker(auto_config);
    expect(eshche_tracker.on_key(key_event('T', en)) == TextTracker::Action::DiscardUndo,
           "eshche_t_waits");
    expect(eshche_tracker.on_key(key_event('O', en)) == TextTracker::Action::DiscardUndo,
           "eshche_to_waits");
    expect(eshche_tracker.on_key(key_event(VK_OEM_3, en)) == TextTracker::Action::AutoConvert,
           "eshche_backtick_converts_early");
    expect_eq(eshche_tracker.converted_word(), L"ещё", "eshche_converted_word");

    // Single-letter particles still wait for a delimiter instead of switching on
    // the first keystroke.
    TextTracker particle_tracker(auto_config);
    expect(particle_tracker.on_key(key_event('C', en)) == TextTracker::Action::DiscardUndo, "particle_c_waits");
    expect(particle_tracker.on_key(key_event(VK_SPACE, en)) == TextTracker::Action::AutoConvert,
           "particle_c_converts_on_space");

    TextTracker hotkey_tracker(auto_config);
    expect(hotkey_tracker.on_key(key_event(VK_PAUSE, en)) == TextTracker::Action::ConvertSelection,
           "pause_without_word_converts_selection");
    auto selection_hotkey = key_event(VK_PAUSE, en);
    selection_hotkey.ctrl = true;
    expect(hotkey_tracker.on_key(selection_hotkey) == TextTracker::Action::ConvertSelection,
           "ctrl_pause_converts_selection");
    expect(hotkey_tracker.on_key(key_event('C', en)) == TextTracker::Action::DiscardUndo, "hotkey_then_type");
    expect(hotkey_tracker.on_key(key_event(VK_PAUSE, en)) == TextTracker::Action::ConvertWord,
           "pause_with_word_converts_word");

    expect(LayoutDetector::should_switch(L"d", L"в", Translator::Layout::En), "particle_d_to_ve");
    expect(LayoutDetector::should_switch(L"b", L"и", Translator::Layout::En), "particle_b_to_i");
    expect(LayoutDetector::should_switch(L"r", L"к", Translator::Layout::En), "particle_r_to_ka");
    expect(LayoutDetector::should_switch(L"c", L"с", Translator::Layout::En), "particle_c_to_es");
    expect(LayoutDetector::should_switch(L"j", L"о", Translator::Layout::En), "particle_j_to_o");
    expect(LayoutDetector::should_switch(L"e", L"у", Translator::Layout::En), "particle_e_to_u");
    expect(LayoutDetector::should_switch(L"f", L"а", Translator::Layout::En), "particle_f_to_a");
    expect(LayoutDetector::should_switch(L"z", L"я", Translator::Layout::En), "particle_z_to_ya");
    expect(!LayoutDetector::should_switch(L"в", L"d", Translator::Layout::Ru), "particle_keep_correct_ru");
    expect(!LayoutDetector::should_switch(L"и", L"b", Translator::Layout::Ru), "particle_keep_correct_ru_i");
    expect(!LayoutDetector::should_switch(L"a", L"ф", Translator::Layout::En), "particle_keep_en_article");
    expect(!LayoutDetector::should_switch(L"i", L"ш", Translator::Layout::En), "particle_keep_en_pronoun");
    expect(LayoutDetector::should_switch(L"ш", L"i", Translator::Layout::Ru), "particle_ru_to_en_i");

    expect(!LayoutDetector::should_switch(L"awb", Translator::convert(L"awb"), Translator::Layout::En),
           "term_awb_known_en");
    expect(!LayoutDetector::should_switch(L"вэд", Translator::convert(L"вэд"), Translator::Layout::Ru),
           "term_ved_known_ru");
    expect(!LayoutDetector::should_switch(L"ндс", Translator::convert(L"ндс"), Translator::Layout::Ru),
           "term_nds_known_ru");
    expect(!LayoutDetector::should_switch(L"еаэс", Translator::convert(L"еаэс"), Translator::Layout::Ru),
           "term_eaes_known_ru");
    expect(!LayoutDetector::should_switch(L"гост", Translator::convert(L"гост"), Translator::Layout::Ru),
           "term_gost_known_ru");
    expect(!LayoutDetector::should_switch(L"тумблер", Translator::convert(L"тумблер"), Translator::Layout::Ru),
           "word_tumbler_kept");
    expect(!LayoutDetector::should_switch(L"будни", Translator::convert(L"будни"), Translator::Layout::Ru),
           "word_budni_kept");
    // Typed in the wrong (English) layout, these must switch to Russian.
    expect(LayoutDetector::should_switch(L"yt", L"не", Translator::Layout::En), "en2ru_ne");
    expect(LayoutDetector::should_switch(L"yevthfwbz", L"нумерация", Translator::Layout::En), "en2ru_numeraciya");
    expect(!LayoutDetector::should_switch(L"Москва", Translator::convert(L"Москва"), Translator::Layout::Ru),
           "city_moscow_kept");
    expect(!LayoutDetector::should_switch(L"Владивосток", Translator::convert(L"Владивосток"),
                                          Translator::Layout::Ru),
           "city_vladivostok_kept");
    expect(!LayoutDetector::should_switch(L"Туапсе", Translator::convert(L"Туапсе"), Translator::Layout::Ru),
           "city_tuapse_kept");
    expect(!LayoutDetector::should_switch(L"Лондон", Translator::convert(L"Лондон"), Translator::Layout::Ru),
           "world_london_kept");
    expect(!LayoutDetector::should_switch(L"Шереметьево", Translator::convert(L"Шереметьево"),
                                          Translator::Layout::Ru),
           "world_sheremetyevo_kept");
    // Symbol heuristic: the wrong-layout form of these words shows a Russian
    // letter that sits on a punctuation key (: [ ] etc.).
    expect(LayoutDetector::should_switch(L":jubyf", L"Жогина", Translator::Layout::En), "sym_zhogina");
    expect(LayoutDetector::should_switch(L"j,]trn", L"объект", Translator::Layout::En), "sym_obekt");
    expect(!LayoutDetector::should_switch(L"hello", L"руддщ", Translator::Layout::En), "sym_keep_hello");
    expect(Translator::convert(L"crfxfnm") == L"скачать", "dl_convert_skachat");
    expect(LayoutDetector::should_switch(L"crfxfnm", L"скачать", Translator::Layout::En), "dl_should_skachat");
    // Two-letter dictionary noise must not block common words any more.
    expect(LayoutDetector::should_switch(L"lf", L"да", Translator::Layout::En), "dropped_noise_lf");
    expect(LayoutDetector::should_switch(L"bp", L"из", Translator::Layout::En), "dl_should_iz");
    expect(LayoutDetector::should_switch(L"ds", L"вы", Translator::Layout::En), "dl_should_vy");
    expect(LayoutDetector::should_switch(L"ult", L"где", Translator::Layout::En), "dl_should_gde");
    // Leading punctuation key that is a Russian letter (б/ю/э) must count.
    expect(Translator::convert(L",hennj") == L"брутто", "dl_convert_brutto");
    expect(LayoutDetector::should_switch(L",hennj", L"брутто", Translator::Layout::En), "dl_should_brutto");
    expect(Translator::convert(L".hbcn") == L"юрист", "dl_convert_yurist");
    expect(LayoutDetector::should_switch(L".hbcn", L"юрист", Translator::Layout::En), "dl_should_yurist");
    expect(LayoutDetector::should_switch(L"nen", L"тут", Translator::Layout::En), "dl_should_tut");
    expect(LayoutDetector::should_switch(L"ble", L"иду", Translator::Layout::En), "dl_should_idu");
    expect(LayoutDetector::should_switch(L"nf", L"та", Translator::Layout::En), "dl_should_ta");
    expect(!LayoutDetector::should_switch(L"my", L"ьн", Translator::Layout::En), "short_en_kept");
    expect(!LayoutDetector::should_switch(L"vpn", Translator::convert(L"vpn"), Translator::Layout::En),
           "it_vpn_kept");
    expect(!LayoutDetector::should_switch(L"json", Translator::convert(L"json"), Translator::Layout::En),
           "it_json_kept");
    expect(!LayoutDetector::should_switch(L"dns", Translator::convert(L"dns"), Translator::Layout::En),
           "it_dns_kept");
    expect(!LayoutDetector::should_switch(L"ос", Translator::convert(L"ос"), Translator::Layout::Ru),
           "it_os_kept");
    expect(!LayoutDetector::should_switch(L"субд", Translator::convert(L"субд"), Translator::Layout::Ru),
           "it_subd_kept");
    expect(!LayoutDetector::should_switch(L"fifa", Translator::convert(L"fifa"), Translator::Layout::En),
           "sport_fifa_kept");
    expect(!LayoutDetector::should_switch(L"нба", Translator::convert(L"нба"), Translator::Layout::Ru),
           "sport_nba_kept");
    expect(!LayoutDetector::should_switch(L"цска", Translator::convert(L"цска"), Translator::Layout::Ru),
           "sport_cska_kept");
    expect(!LayoutDetector::should_switch(L"че", Translator::convert(L"че"), Translator::Layout::Ru),
           "sport_che_kept");
    expect(!LayoutDetector::should_switch(L"nato", Translator::convert(L"nato"), Translator::Layout::En),
           "mil_nato_kept");
    expect(!LayoutDetector::should_switch(L"вдв", Translator::convert(L"вдв"), Translator::Layout::Ru),
           "mil_vdv_kept");
    expect(!LayoutDetector::should_switch(L"бпла", Translator::convert(L"бпла"), Translator::Layout::Ru),
           "mil_bpla_kept");
    expect(!LayoutDetector::should_switch(L"dna", Translator::convert(L"dna"), Translator::Layout::En),
           "sci_dna_kept");
    expect(!LayoutDetector::should_switch(L"кпд", Translator::convert(L"кпд"), Translator::Layout::Ru),
           "sci_kpd_kept");
    expect(!LayoutDetector::should_switch(L"эдс", Translator::convert(L"эдс"), Translator::Layout::Ru),
           "sci_eds_kept");
    expect(!LayoutDetector::should_switch(L"ghz", Translator::convert(L"ghz"), Translator::Layout::En),
           "unit_ghz_kept");
    expect(!LayoutDetector::should_switch(L"км", Translator::convert(L"км"), Translator::Layout::Ru),
           "unit_km_kept");
    expect(!LayoutDetector::should_switch(L"вт", Translator::convert(L"вт"), Translator::Layout::Ru),
           "unit_vt_kept");
    expect(!LayoutDetector::should_switch(L"гк", Translator::convert(L"гк"), Translator::Layout::Ru),
           "law_gk_kept");
    expect(!LayoutDetector::should_switch(L"еспч", Translator::convert(L"еспч"), Translator::Layout::Ru),
           "law_espch_kept");
    expect(!LayoutDetector::should_switch(L"ип", Translator::convert(L"ип"), Translator::Layout::Ru),
           "law_ip_kept");
    expect(!LayoutDetector::should_switch(L"imho", Translator::convert(L"imho"), Translator::Layout::En),
           "net_imho_kept");
    expect(!LayoutDetector::should_switch(L"лс", Translator::convert(L"лс"), Translator::Layout::Ru),
           "net_ls_kept");
    expect(!LayoutDetector::should_switch(L"имхо", Translator::convert(L"имхо"), Translator::Layout::Ru),
           "net_imho_ru_kept");
    expect(!LayoutDetector::should_switch(L"npc", Translator::convert(L"npc"), Translator::Layout::En),
           "game_npc_kept");
    expect(!LayoutDetector::should_switch(L"нпс", Translator::convert(L"нпс"), Translator::Layout::Ru),
           "game_nps_kept");
    expect(!LayoutDetector::should_switch(L"сми", Translator::convert(L"сми"), Translator::Layout::Ru),
           "media_smi_kept");
    expect(!LayoutDetector::should_switch(L"usa", Translator::convert(L"usa"), Translator::Layout::En),
           "geo_usa_kept");
    expect(!LayoutDetector::should_switch(L"сша", Translator::convert(L"сша"), Translator::Layout::Ru),
           "geo_ssha_kept");
    expect(!LayoutDetector::should_switch(L"рф", Translator::convert(L"рф"), Translator::Layout::Ru),
           "geo_rf_kept");
    expect(!LayoutDetector::should_switch(L"abs", Translator::convert(L"abs"), Translator::Layout::En),
           "auto_abs_kept");
    expect(!LayoutDetector::should_switch(L"двс", Translator::convert(L"двс"), Translator::Layout::Ru),
           "auto_dvs_kept");
    expect(!LayoutDetector::should_switch(L"акпп", Translator::convert(L"акпп"), Translator::Layout::Ru),
           "auto_akpp_kept");
    expect(!LayoutDetector::should_switch(L"ижс", Translator::convert(L"ижс"), Translator::Layout::Ru),
           "estate_izhs_kept");
    expect(!LayoutDetector::should_switch(L"тсж", Translator::convert(L"тсж"), Translator::Layout::Ru),
           "estate_tszh_kept");
    // Symmetric guard: a common English prefix must not turn into a short term.
    expect(!LayoutDetector::should_switch(L"ptsd", Translator::convert(L"ptsd"), Translator::Layout::En),
           "med_ptsd_kept");
    expect(!LayoutDetector::should_switch(L"сдвг", Translator::convert(L"сдвг"), Translator::Layout::Ru),
           "med_sdvg_kept");
    expect(!LayoutDetector::should_switch(L"pvc", Translator::convert(L"pvc"), Translator::Layout::En),
           "chem_pvc_kept");
    expect(!LayoutDetector::should_switch(L"pwm", Translator::convert(L"pwm"), Translator::Layout::En),
           "hw_pwm_kept");
    expect(!LayoutDetector::should_switch(L"oop", Translator::convert(L"oop"), Translator::Layout::En),
           "dev_oop_kept");
    expect(!LayoutDetector::should_switch(L"бжу", Translator::convert(L"бжу"), Translator::Layout::Ru),
           "food_bzhu_kept");
    expect(!LayoutDetector::should_switch(L"тасс", Translator::convert(L"тасс"), Translator::Layout::Ru),
           "media_tass_kept");
    expect(!LayoutDetector::should_switch(L"gdpr", Translator::convert(L"gdpr"), Translator::Layout::En),
           "biz_gdpr_kept");
    expect(!LayoutDetector::should_switch(L"пвз", Translator::convert(L"пвз"), Translator::Layout::Ru),
           "biz_pvz_kept");
    expect(!LayoutDetector::should_switch(L"рпц", Translator::convert(L"рпц"), Translator::Layout::Ru),
           "rel_rpc_kept");
    expect(!LayoutDetector::should_switch(L"ur", L"гк", Translator::Layout::En), "guard_short_term_kept");
    expect(LayoutDetector::should_switch(L"nj", L"то", Translator::Layout::En), "guard_short_term_converts");
    {
        AppConfig tumbler_config{};
        tumbler_config.auto_switch = true;
        tumbler_config.ignore_password_fields = false;
        TextTracker tumbler_tracker(tumbler_config);
        // "тум" typed in Russian is a valid prefix of "тумблер"/"туман" and must
        // not be converted early (N/E/V keys in the Russian layout: т/у/м).
        expect(tumbler_tracker.on_key(key_event('N', ru)) == TextTracker::Action::DiscardUndo,
               "tumbler_t_typed");
        expect(tumbler_tracker.on_key(key_event('E', ru)) == TextTracker::Action::DiscardUndo,
               "tumbler_tu_typed");
        expect(tumbler_tracker.on_key(key_event('V', ru)) == TextTracker::Action::DiscardUndo,
               "tumbler_tum_not_early");
    }
    {
        AppConfig name_config{};
        name_config.auto_switch = true;
        name_config.ignore_password_fields = false;
        TextTracker zahar(name_config);
        const UINT zahar_keys[] = {'P', 'F', VK_OEM_4, 'F', 'H'};
        TextTracker::Action last = TextTracker::Action::None;
        for (const UINT vk : zahar_keys) {
            last = zahar.on_key(key_event(vk, ru));
        }
        expect(last == TextTracker::Action::DiscardUndo, "name_zahar_no_early");

        TextTracker zhogina(name_config);
        const UINT zhogina_keys[] = {VK_OEM_1, 'J', 'U', 'B', 'Y', 'F'};
        last = TextTracker::Action::None;
        for (const UINT vk : zhogina_keys) {
            last = zhogina.on_key(key_event(vk, ru));
        }
        expect(last == TextTracker::Action::DiscardUndo, "name_zhogina_no_early");

        // Same surname typed in the wrong (English) layout converts early.
        TextTracker zhogina_en(name_config);
        auto colon = key_event(VK_OEM_1, en);
        colon.shift = true;
        expect(zhogina_en.on_key(colon) == TextTracker::Action::DiscardUndo, "zhogina_en_colon");
        expect(zhogina_en.on_key(key_event('J', en)) == TextTracker::Action::DiscardUndo, "zhogina_en_j");
        expect(zhogina_en.on_key(key_event('U', en)) == TextTracker::Action::AutoConvert, "zhogina_en_early");

        // Infinitive "скачать" typed in the wrong layout converts once complete.
        TextTracker skachat_en(name_config);
        TextTracker::Action sk_action = TextTracker::Action::DiscardUndo;
        for (const wchar_t* p = L"CRFXFNM"; *p != L'\0'; ++p) {
            sk_action = skachat_en.on_key(key_event(*p, en));
        }
        expect(sk_action == TextTracker::Action::AutoConvert, "skachat_en_early");
    }

    {
        AppConfig fin_config{};
        fin_config.auto_switch = true;
        fin_config.ignore_password_fields = false;
        const UINT hello[] = {'H', 'E', 'L', 'L', 'O'};

        TextTracker space_tracker(fin_config);
        for (const UINT vk : hello) {
            static_cast<void>(space_tracker.on_key(key_event(vk, en)));
        }
        expect(space_tracker.on_key(key_event(VK_SPACE, en)) == TextTracker::Action::DiscardUndo,
               "finalize_space_discard");
        expect(space_tracker.finalized(), "finalize_space_kept");
        expect_eq(space_tracker.current_word(), L"hello", "finalize_word_kept");
        expect(space_tracker.on_key(key_event('X', en)) == TextTracker::Action::DiscardUndo,
               "finalize_type_after");
        expect(!space_tracker.finalized(), "finalize_reset_on_type");

        TextTracker enter_tracker(fin_config);
        for (const UINT vk : hello) {
            static_cast<void>(enter_tracker.on_key(key_event(vk, en)));
        }
        expect(enter_tracker.on_key(key_event(VK_RETURN, en)) == TextTracker::Action::DiscardUndo,
               "enter_discard");
        expect(!enter_tracker.finalized(), "enter_not_kept_by_default");

        fin_config.keep_after_enter_tab = true;
        TextTracker enter_keep_tracker(fin_config);
        for (const UINT vk : hello) {
            static_cast<void>(enter_keep_tracker.on_key(key_event(vk, en)));
        }
        expect(enter_keep_tracker.on_key(key_event(VK_RETURN, en)) == TextTracker::Action::DiscardUndo,
               "enter_keep_discard");
        expect(enter_keep_tracker.finalized(), "enter_kept_when_enabled");
    }
    expect(!LayoutDetector::should_switch(L"тн", Translator::convert(L"тн"), Translator::Layout::Ru),
           "term_tn_known_ru");
    expect(!LayoutDetector::should_switch(L"И.И.", L"B.B.", Translator::Layout::Ru), "initials_ru_kept");
    expect(!LayoutDetector::should_switch(L"b.b", L"и.и", Translator::Layout::En), "initials_en_kept");
    expect(!LayoutDetector::should_switch(L"мрт", Translator::convert(L"мрт"), Translator::Layout::Ru),
           "term_mrt_known_ru");
    expect(!LayoutDetector::should_switch(L"егэ", Translator::convert(L"егэ"), Translator::Layout::Ru),
           "term_ege_known_ru");
    expect(!LayoutDetector::should_switch(L"жкх", Translator::convert(L"жкх"), Translator::Layout::Ru),
           "term_zhkh_known_ru");
    expect(!LayoutDetector::should_switch(L"снип", Translator::convert(L"снип"), Translator::Layout::Ru),
           "term_snip_known_ru");
    expect(!LayoutDetector::should_switch(L"ооо", Translator::convert(L"ооо"), Translator::Layout::Ru),
           "term_ooo_known_ru");
    expect(!LayoutDetector::should_switch(L"унк", Translator::convert(L"унк"), Translator::Layout::Ru),
           "term_unk_known_ru");
    expect(!LayoutDetector::should_switch(L"сбп", Translator::convert(L"сбп"), Translator::Layout::Ru),
           "term_sbp_known_ru");
    expect(!LayoutDetector::should_switch(L"мсфо", Translator::convert(L"мсфо"), Translator::Layout::Ru),
           "term_msfo_known_ru");
    expect(!LayoutDetector::should_switch(L"ккт", Translator::convert(L"ккт"), Translator::Layout::Ru),
           "term_kkt_known_ru");
    expect(!LayoutDetector::should_switch(L"фтс", Translator::convert(L"фтс"), Translator::Layout::Ru),
           "term_fts_known_ru");
    expect(!LayoutDetector::should_switch(L"дт", Translator::convert(L"дт"), Translator::Layout::Ru),
           "term_dt_known_ru");
    expect(!LayoutDetector::should_switch(L"гтд", Translator::convert(L"гтд"), Translator::Layout::Ru),
           "term_gtd_known_ru");
    expect(!LayoutDetector::should_switch(L"цэд", Translator::convert(L"цэд"), Translator::Layout::Ru),
           "term_ced_known_ru");
    expect(!LayoutDetector::should_switch(L"мапп", Translator::convert(L"мапп"), Translator::Layout::Ru),
           "term_mapp_known_ru");
    expect(!LayoutDetector::should_switch(L"цту", Translator::convert(L"цту"), Translator::Layout::Ru),
           "term_ctu_known_ru");
    expect(!LayoutDetector::should_switch(L"двту", Translator::convert(L"двту"), Translator::Layout::Ru),
           "term_dvtu_known_ru");
    expect(!LayoutDetector::should_switch(L"цат", Translator::convert(L"цат"), Translator::Layout::Ru),
           "term_cat_known_ru");
    expect(!LayoutDetector::should_switch(L"ап", Translator::convert(L"ап"), Translator::Layout::Ru),
           "term_ap_known_ru");

    // --- JSON helper --------------------------------------------------------
    {
        JsonValue root;
        std::string error;
        expect(
            JsonValue::parse(
                "{\"name\":\"\\u041f\\u0440\\u0438\\u0432\\u0435\\u0442\", \"items\":[{\"n\":-2,\"ok\":true}]}",
                root,
                error),
            "json_parse_nested");
        const JsonValue* items = root.find("items");
        expect(items != nullptr && items->is_array() && items->as_array().size() == 1, "json_parse_array");
        if (items != nullptr && !items->as_array().empty()) {
            const JsonValue* number = items->as_array()[0].find("n");
            expect(number != nullptr && number->as_int() == -2, "json_negative_int");
            const JsonValue* flag = items->as_array()[0].find("ok");
            expect(flag != nullptr && flag->as_bool(), "json_bool");
        }
        std::string stringified = JsonValue::stringify(root, 0);
        JsonValue roundtrip;
        expect(JsonValue::parse(stringified, roundtrip, error), "json_roundtrip");
        expect(roundtrip.find("name") != nullptr && roundtrip.find("name")->as_string() == "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", "json_unicode_escape");
        expect(!JsonValue::parse("{\"a\": }", roundtrip, error) && !error.empty(), "json_error");
    }

    // --- Rule engine --------------------------------------------------------
    {
        std::vector<Rule> parsed;
        std::wstring error;
        expect(
            RuleEngine::parse_text(
                L"# comment\n100 keep exact cs token MyBrand\n50 convert prefix ci token zzzq\n",
                parsed,
                error),
            "rules_parse");
        expect(parsed.size() == 2 && parsed[0].priority == 100 && parsed[0].case_sensitive, "rules_fields");
        std::vector<Rule> bad_rules;
        expect(!RuleEngine::parse_text(L"10 keep wrong ci token x", bad_rules, error), "rules_bad_match");
        expect(!RuleEngine::parse_text(L"x keep exact ci token x", bad_rules, error), "rules_bad_priority");

        std::vector<Rule> good;
        expect(RuleEngine::parse_text(RuleEngine::format_text(parsed), good, error) && good.size() == 2, "rules_roundtrip");
        expect(!good.empty() && good[0].pattern == "MyBrand" && good[0].action == RuleAction::Keep, "rules_roundtrip_pattern");

        RuleEngine::set_rules(parsed);
        expect(RuleEngine::evaluate(L"MyBrand", L"ЬнИкфтв") == RuleDecision::Keep, "rule_keep_case");
        expect(RuleEngine::evaluate(L"mybrand", L"ьнИкфтв") == RuleDecision::NoOpinion, "rule_case_sensitive");
        expect(RuleEngine::evaluate(L"zzzqANY", L"яяяйФТН") == RuleDecision::Convert, "rule_convert_prefix");

        // Explicit convert overrides dictionary heuristics, keep blocks conversion.
        expect(LayoutDetector::should_switch(L"zzzq", L"яяяй", Translator::Layout::En), "rule_convert_override");
        // A convert rule describes typed input and must not switch converted text back.
        std::vector<Rule> typed_only_rule;
        expect(RuleEngine::parse_text(L"100 convert prefix ci token zzzz\n", typed_only_rule, error), "rule_typed_only_parse");
        RuleEngine::set_rules(typed_only_rule);
        expect(RuleEngine::evaluate(L"zzzz", L"яяяя") == RuleDecision::Convert, "rule_convert_matches_typed");
        expect(RuleEngine::evaluate(L"яяяя", L"zzzz") == RuleDecision::NoOpinion, "rule_convert_ignores_converted");
        std::vector<Rule> keep_rule;
        expect(RuleEngine::parse_text(L"200 keep exact ci token ghbdtn\n", keep_rule, error), "rule_keep_parse");
        RuleEngine::set_rules(keep_rule);
        expect(!LayoutDetector::should_switch(L"ghbdtn", L"привет", Translator::Layout::En), "rule_keep_blocks");
        // Higher priority convert beats lower-priority keep.
        std::vector<Rule> priority_rules;
        expect(
            RuleEngine::parse_text(
                L"300 convert exact ci token ghbdtn\n200 keep exact ci token ghbdtn\n",
                priority_rules,
                error),
            "rule_priority_parse");
        RuleEngine::set_rules(priority_rules);
        expect(LayoutDetector::should_switch(L"ghbdtn", L"привет", Translator::Layout::En), "rule_priority_wins");
        // Hyphen scope.
        std::vector<Rule> hyphen_rules;
        expect(
            RuleEngine::parse_text(L"100 keep exact ci parts brand\n", hyphen_rules, error),
            "rule_parts_parse");
        RuleEngine::set_rules(hyphen_rules);
        expect(RuleEngine::evaluate(L"my-brand", L"ьн-икфтв") == RuleDecision::Keep, "rule_parts_match");
        RuleEngine::clear();
    }

    // --- Curated triggers ---------------------------------------------------
    {
        expect(Triggers::size(Translator::Layout::En) >= 1000, "triggers_en_loaded");
        expect(Triggers::size(Translator::Layout::Ru) >= 1000, "triggers_ru_loaded");
        expect(Triggers::has(L"ckj", Translator::Layout::En), "trigger_ckj_present");
        expect(LayoutDetector::should_switch_early(L"ckj", L"сло", Translator::Layout::En), "trigger_ckj_early");
        expect(!LayoutDetector::should_switch_early(L"hel", L"руд", Translator::Layout::En), "trigger_source_prefix_guard");
        AppConfig trigger_config{};
        trigger_config.ignore_password_fields = false;
        TextTracker trigger_tracker(trigger_config);
        TextTracker::Action action = TextTracker::Action::None;
        for (const UINT vk : {'C', 'K', 'J'}) {
            action = trigger_tracker.on_key(key_event(vk, en));
        }
        expect(action == TextTracker::Action::AutoConvert, "trigger_tracker_early");
        expect(trigger_tracker.plan_auto(true).switch_layout, "trigger_plan_layout");
        // A keep rule suppresses an otherwise valid early trigger.
        std::vector<Rule> trigger_keep;
        std::wstring trigger_error;
        expect(RuleEngine::parse_text(L"500 keep prefix ci token ck\n", trigger_keep, trigger_error), "trigger_keep_parse");
        RuleEngine::set_rules(trigger_keep);
        expect(!LayoutDetector::should_switch_early(L"ckj", L"сло", Translator::Layout::En), "trigger_rule_keep");
        RuleEngine::clear();
    }

    // --- Case corrections and ALL CAPS -------------------------------------
    {
        LayoutDetector::set_behavior_options(LayoutDetector::BehaviorOptions{});
        const std::wstring two_upper_converted = Translator::convert(L"ПРивет");
        const auto two = LayoutDetector::decide(
            L"ПРивет", two_upper_converted, Translator::Layout::Ru, 3, true, false, false);
        expect(!two.switch_layout && two.rewrite_case, "case_two_upper_rewrites");
        expect(two.correction == LayoutDetector::CaseCorrection::TwoUpperLetters, "case_two_upper_kind");
        expect_eq(two.output, L"Привет", "case_two_upper_output");

        const auto inverted = LayoutDetector::decide(
            L"пРИВЕТ", Translator::convert(L"пРИВЕТ"), Translator::Layout::Ru, 3, true, true, false);
        expect(!inverted.switch_layout && inverted.rewrite_case, "case_inverted_rewrites");
        expect(inverted.correction == LayoutDetector::CaseCorrection::InvertedCase, "case_inverted_kind");
        expect_eq(inverted.output, L"привет", "case_inverted_output");
        const auto not_caps = LayoutDetector::decide(
            L"пРИВЕТ", Translator::convert(L"пРИВЕТ"), Translator::Layout::Ru, 3, true, false, false);
        expect(!not_caps.rewrite_case && not_caps.correction == LayoutDetector::CaseCorrection::None,
               "case_inverted_requires_caps");

        expect(!LayoutDetector::should_switch(L"GHBDTN", L"ПРИВЕТ", Translator::Layout::En),
               "caps_all_caps_kept");
        expect(LayoutDetector::should_switch(L"Ghbdtn", L"Привет", Translator::Layout::En),
               "caps_title_switches");
        expect(LayoutDetector::should_switch(L"Passw0rd!", L"Зфыыц0кв!", Translator::Layout::En) == false,
               "secret_token_auto_blocked");
        LayoutDetector::BehaviorOptions no_secret = LayoutDetector::BehaviorOptions{};
        no_secret.ignore_password_like_tokens = false;
        LayoutDetector::set_behavior_options(no_secret);
        expect(LayoutDetector::should_switch(L"Ghbdtn1!", L"Привет1!", Translator::Layout::En),
               "without_heuristic_switch");
        LayoutDetector::set_behavior_options(LayoutDetector::BehaviorOptions{});
        // Explicit rule convert overrides the ALL CAPS guard.
        std::vector<Rule> caps_rule;
        std::wstring caps_error;
        expect(RuleEngine::parse_text(L"100 convert exact cs token GHBDTN\n", caps_rule, caps_error), "caps_rule_parse");
        RuleEngine::set_rules(caps_rule);
        expect(LayoutDetector::should_switch(L"GHBDTN", L"ПРИВЕТ", Translator::Layout::En), "caps_rule_override");
        expect(LayoutDetector::should_switch_early(L"GHBDTN", L"ПРИВЕТ", Translator::Layout::En),
               "caps_rule_override_early");
        RuleEngine::clear();
    }

    // --- TextTracker case and trigger integration --------------------------
    {
        AppConfig case_config{};
        case_config.ignore_password_fields = false;

        TextTracker two_tracker(case_config);
        const UINT two_keys[] = {'G', 'H', 'B', 'D', 'T', 'N'};
        TextTracker::Action last = TextTracker::Action::None;
        for (std::size_t i = 0; i < std::size(two_keys); ++i) {
            auto ev = key_event(two_keys[i], ru);
            ev.shift = i < 2;
            last = two_tracker.on_key(ev);
        }
        expect_eq(two_tracker.current_word(), L"ПРивет", "tracker_two_typed");
        expect(two_tracker.on_key(key_event(VK_SPACE, ru)) == TextTracker::Action::AutoConvert, "tracker_two_auto");
        const auto two_plan = two_tracker.plan_auto(false);
        expect(two_plan.rewrite_case && !two_plan.switch_layout && two_plan.output == L"Привет", "tracker_two_plan");

        TextTracker inverted_tracker(case_config);
        const UINT inv_keys[] = {'G', 'H', 'B', 'D', 'T', 'N'};
        last = TextTracker::Action::None;
        for (const UINT vk : inv_keys) {
            auto ev = key_event(vk, ru);
            ev.caps = true;
            ev.shift = vk == 'G';
            last = inverted_tracker.on_key(ev);
        }
        expect_eq(inverted_tracker.current_word(), L"пРИВЕТ", "tracker_inverted_typed");
        auto space = key_event(VK_SPACE, ru);
        space.caps = true;
        expect(inverted_tracker.on_key(space) == TextTracker::Action::AutoConvert, "tracker_inverted_auto");
        const auto inv_plan = inverted_tracker.plan_auto(false);
        expect(inv_plan.rewrite_case && inv_plan.output == L"привет", "tracker_inverted_plan");

        TextTracker caps_tracker(case_config);
        for (const UINT vk : two_keys) {
            auto ev = key_event(vk, en);
            ev.shift = true;
            static_cast<void>(caps_tracker.on_key(ev));
        }
        expect_eq(caps_tracker.current_word(), L"GHBDTN", "tracker_caps_typed");
        expect(caps_tracker.on_key(key_event(VK_SPACE, en)) == TextTracker::Action::DiscardUndo, "tracker_caps_no_auto");
        expect(!caps_tracker.plan_auto(false).switch_layout, "tracker_caps_plan_keep");
    }

    // --- Updater versions and RC releases ----------------------------------
    {
        expect(Updater::is_newer_version(L"v1.0RC", L"0.994 beta"), "updater_rc_newer_than_beta");
        expect(Updater::is_newer_version(L"v1.0RC", L"0.993 beta"), "updater_rc_newer_than_0993");
        expect(Updater::is_newer_version(L"v1.0", L"v1.0RC"), "updater_final_newer_than_rc");
        expect(Updater::is_newer_version(L"v1.0RC2", L"v1.0RC"), "updater_rc2_newer_than_rc");
        expect(!Updater::is_newer_version(L"v1.0-rc", L"v1.0RC"), "updater_rc_same");
        expect(!Updater::is_newer_version(L"v1.0-beta", L"v1.0RC"), "updater_beta_older_than_rc");
        expect(!Updater::is_newer_version(L"0.994 beta", L"v0.994-beta"), "updater_same_version_suffix");
        expect(Updater::is_newer_version(L"v0.994.1-beta", L"0.994 beta"), "updater_patch_newer");
        expect(Updater::is_newer_version(L"v0.1000 beta", L"0.994 beta"), "updater_numeric_compare");

        const std::string releases = R"json([
          {"tag_name":"v0.994-beta","draft":false,"prerelease":true,"body":"old",
           "assets":[{"name":"Swaply-0.994-beta-setup.exe","browser_download_url":"https://github.com/TAPZAH/swaply/releases/download/v0.994-beta/Swaply-0.994-beta-setup.exe"}]},
          {"tag_name":"v1.0RC","draft":false,"prerelease":true,"body":"RC notes",
           "assets":[{"name":"Swaply-1.0RC-portable.zip","browser_download_url":"https://github.com/TAPZAH/swaply/releases/download/v1.0RC/Swaply-1.0RC-portable.zip"},
                      {"name":"Swaply-1.0RC-setup.exe","browser_download_url":"https://github.com/TAPZAH/swaply/releases/download/v1.0RC/Swaply-1.0RC-setup.exe"}]},
          {"tag_name":"v0.993-beta","draft":false,"prerelease":true,"body":"older",
           "assets":[{"name":"Swaply-0.993-beta-setup.exe","browser_download_url":"https://github.com/TAPZAH/swaply/releases/download/v0.993-beta/Swaply-0.993-beta-setup.exe"}]}
        ])json";
        UpdateInfo info;
        expect(Updater::parse_releases(releases, L"0.993 beta", info), "updater_parse_releases");
        expect(info.available && info.version == L"v1.0RC", "updater_selects_rc");
        expect(info.url == L"https://github.com/TAPZAH/swaply/releases/download/v1.0RC/Swaply-1.0RC-setup.exe",
               "updater_rc_setup_url");
        expect(info.notes == L"RC notes", "updater_rc_notes");

        UpdateInfo same;
        expect(Updater::parse_releases(releases, L"v1.0RC", same), "updater_parse_current_rc");
        expect(!same.available && !same.check_failed, "updater_rc_is_current");

        expect(Updater::parse_releases("[{\"draft\":false}]", L"0.994 beta", same), "updater_parse_no_tag");
        expect(!same.available && !same.check_failed, "updater_no_tag_not_error");
        expect(!Updater::parse_releases("not-json", L"0.994 beta", same), "updater_malformed_json");
    }

    // --- Application profiles and exclusions -------------------------------
    {
        expect(AppProfiles::matches_process(L"game.exe", L"GAME.EXE"), "profile_process_ci");
        expect(AppProfiles::matches_process(L"game*.exe", L"game-launcher.exe"), "profile_process_wildcard");
        expect(!AppProfiles::matches_process(L"game.exe", L"game.exe.bak"), "profile_process_exact");
        expect(AppProfiles::matches_title(L"KeePass", L"KeePassXC - База.kdbx"), "profile_title_substring");
        expect(AppProfiles::matches_folder(L"C:\\Games", L"c:/games/Sub/game.exe"), "profile_folder_prefix");
        expect(!AppProfiles::matches_folder(L"C:\\Games", L"C:\\Games2\\game.exe"), "profile_folder_boundary");

        AppConfig config{};
        config.auto_switch = true;
        config.excluded_processes = {"game.exe"};
        config.excluded_folders = {"C:\\Secret"};
        WindowInfo game;
        game.process_name = L"GAME.EXE";
        game.process_path = L"C:\\Games\\game.exe";
        game.title = L"Game";
        const AppPolicy excluded = AppProfiles::resolve(config, game);
        expect(excluded.excluded && !excluded.auto_switch && !excluded.manual_hotkeys && excluded.full_unhook,
               "profile_exclusion_policy");

        WindowInfo secret;
        secret.process_name = L"client.exe";
        secret.process_path = L"c:\\secret\\bin\\client.exe";
        expect(AppProfiles::resolve(config, secret).excluded, "profile_folder_exclusion");

        AppConfig profiled{};
        profiled.selection_mode = SelectionMode::Auto;
        profiled.clipboard_timeout_ms = 400;
        profiled.clipboard_restore_delay_ms = 70;
        AppProfile p1;
        p1.name = "Terminal";
        p1.processes = {"terminal.exe"};
        p1.titles = {"terminal"};
        p1.auto_switch = false;
        p1.manual_hotkeys = true;
        p1.selection_mode = SelectionMode::Clipboard;
        p1.selection_mode_inherit = false;
        p1.clipboard_timeout_ms = 900;
        p1.clipboard_restore_delay_ms = 120;
        AppProfile p2;
        p2.name = "Fallback";
        p2.processes = {"terminal.exe"};
        p2.auto_switch = true;
        p2.selection_mode = SelectionMode::Uia;
        p2.selection_mode_inherit = false;
        profiled.app_profiles = {p1, p2};
        WindowInfo term;
        term.process_name = L"terminal.exe";
        term.title = L"My Terminal - tab";
        term.process_path = L"C:\\Apps\\terminal.exe";
        const AppPolicy p = AppProfiles::resolve(profiled, term);
        expect(!p.auto_switch && p.manual_hotkeys, "profile_auto_off_hotkeys_on");
        expect(p.selection_mode == SelectionMode::Clipboard && p.clipboard_timeout_ms == 900 &&
                   p.clipboard_restore_delay_ms == 120, "profile_selection_override");
        term.title = L"Editor";
        const AppPolicy fallback = AppProfiles::resolve(profiled, term);
        expect(fallback.auto_switch && fallback.selection_mode == SelectionMode::Uia &&
                   fallback.clipboard_timeout_ms == 400, "profile_first_match_and_inherit");
    }

    if (g_failed != 0) {
        std::cerr << g_failed << " test(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
