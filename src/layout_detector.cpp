#include "layout_detector.h"

#include "rules.h"
#include "triggers.h"
#include "utf8.h"
#include "word_index.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <unordered_set>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace {

[[nodiscard]] bool is_latin(wchar_t ch) noexcept {
    return (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z');
}

[[nodiscard]] bool is_cyrillic(wchar_t ch) noexcept {
    return (ch >= 0x0400 && ch <= 0x04FF);
}

[[nodiscard]] wchar_t fold_char(wchar_t ch) noexcept {
    if (ch >= L'A' && ch <= L'Z') {
        return static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (ch >= L'А' && ch <= L'Я') {
        return static_cast<wchar_t>(ch - L'А' + L'а');
    }
    if (ch == L'Ё') {
        return L'е';
    }
    if (ch == L'ё') {
        return L'е';
    }
    return ch;
}

[[nodiscard]] wchar_t proto_fold_char(wchar_t ch) noexcept {
    if (ch >= L'A' && ch <= L'Z') {
        return static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (ch >= L'А' && ch <= L'Я') {
        return static_cast<wchar_t>(ch - L'А' + L'а');
    }
    if (ch == L'Ё') {
        return L'ё';
    }
    return ch;
}

[[nodiscard]] std::wstring letter_core(std::wstring_view text) {
    std::wstring core;
    core.reserve(text.size());
    for (const wchar_t ch : text) {
        if (is_latin(ch) || is_cyrillic(ch)) {
            core.push_back(fold_char(ch));
        }
    }
    return core;
}

constexpr const wchar_t* kEnglish[] = {
    L"able", L"about", L"above", L"accept", L"access", L"account", L"across", L"action",
    L"actually", L"add", L"address", L"after", L"again", L"against", L"ago", L"agree",
    L"ahead", L"air", L"all", L"allow", L"almost", L"alone", L"along", L"already",
    L"also", L"always", L"among", L"and", L"animal", L"another", L"answer", L"any",
    L"anyone", L"anything", L"app", L"appear", L"apple", L"apply", L"area", L"argument",
    L"around", L"arrive", L"art", L"ask", L"attack", L"attention", L"available", L"away",
    L"baby", L"back", L"bad", L"bag", L"ball", L"bank", L"bar", L"base", L"be", L"beat",
    L"beautiful", L"because", L"become", L"bed", L"been", L"before", L"begin", L"behind",
    L"being", L"believe", L"below", L"best", L"better", L"between", L"big", L"bill",
    L"bit", L"black", L"block", L"blood", L"blue", L"board", L"body", L"book", L"both",
    L"box", L"boy", L"break", L"bring", L"brother", L"brown", L"build", L"building",
    L"business", L"but", L"buy", L"call", L"came", L"can", L"car", L"card", L"care",
    L"carry", L"case", L"catch", L"cause", L"cell", L"center", L"certain", L"change",
    L"character", L"charge", L"check", L"child", L"children", L"choice", L"choose",
    L"city", L"class", L"clean", L"clear", L"click", L"close", L"code", L"cold",
    L"college", L"color", L"come", L"comment", L"common", L"community", L"company",
    L"compare", L"complete", L"computer", L"condition", L"consider", L"continue",
    L"control", L"cook", L"copy", L"correct", L"cost", L"could", L"country", L"couple",
    L"course", L"cover", L"create", L"cross", L"culture", L"current", L"cut", L"dark",
    L"data", L"date", L"daughter", L"day", L"dead", L"deal", L"death", L"debug",
    L"decide", L"deep", L"default", L"delete", L"describe", L"design", L"develop",
    L"did", L"die", L"difference", L"different", L"difficult", L"dinner", L"direction",
    L"discover", L"discuss", L"do", L"doctor", L"does", L"dog", L"done", L"dont",
    L"door", L"down", L"download", L"draw", L"dream", L"drive", L"drop", L"during",
    L"each", L"early", L"earth", L"easy", L"eat", L"economic", L"edge", L"education",
    L"effect", L"effort", L"eight", L"either", L"else", L"email", L"end", L"energy",
    L"english", L"enough", L"enter", L"environment", L"error", L"especially", L"even",
    L"evening", L"event", L"ever", L"every", L"everyone", L"everything", L"example",
    L"exist", L"expect", L"experience", L"explain", L"extra", L"eye", L"face", L"fact",
    L"fail", L"fall", L"family", L"far", L"fast", L"father", L"fear", L"feature",
    L"feel", L"few", L"field", L"fight", L"figure", L"file", L"fill", L"film", L"final",
    L"finally", L"find", L"fine", L"finger", L"finish", L"fire", L"first", L"fish",
    L"fit", L"five", L"floor", L"fly", L"focus", L"follow", L"food", L"foot", L"for",
    L"force", L"foreign", L"forget", L"form", L"former", L"forward", L"four", L"free",
    L"friend", L"from", L"front", L"full", L"function", L"future", L"game", L"garden",
    L"gas", L"general", L"get", L"girl", L"give", L"glass", L"go", L"goal", L"going",
    L"good", L"got", L"government", L"great", L"green", L"ground", L"group", L"grow",
    L"guess", L"gun", L"guy", L"had", L"hair", L"half", L"hand", L"hang", L"happen",
    L"happy", L"hard", L"has", L"have", L"he", L"head", L"health", L"hear", L"heart",
    L"heat", L"heavy", L"hello", L"help", L"her", L"here", L"herself", L"hey", L"hi",
    L"high", L"him", L"himself", L"his", L"history", L"hit", L"hold", L"home", L"hope",
    L"hospital", L"hot", L"hotel", L"hour", L"house", L"how", L"however", L"human",
    L"hundred", L"husband", L"idea", L"identify", L"if", L"image", L"imagine", L"impact",
    L"implement", L"important", L"in", L"include", L"including", L"increase", L"indeed",
    L"indicate", L"individual", L"industry", L"info", L"information", L"inside",
    L"instead", L"interest", L"international", L"internet", L"into", L"involve",
    L"issue", L"it", L"item", L"its", L"itself", L"job", L"join", L"just", L"keep",
    L"key", L"kid", L"kill", L"kind", L"kitchen", L"know", L"knowledge", L"land",
    L"language", L"large", L"last", L"late", L"later", L"laugh", L"law", L"lay",
    L"lead", L"learn", L"least", L"leave", L"left", L"leg", L"legal", L"less", L"let",
    L"letter", L"level", L"library", L"lie", L"life", L"light", L"like", L"likely",
    L"line", L"link", L"list", L"listen", L"little", L"live", L"local", L"lock",
    L"login", L"long", L"look", L"lose", L"loss", L"lot", L"love", L"low", L"machine",
    L"main", L"major", L"make", L"man", L"manage", L"many", L"map", L"market", L"marry",
    L"match", L"material", L"matter", L"may", L"maybe", L"me", L"mean", L"measure",
    L"media", L"medical", L"meet", L"member", L"memory", L"mention", L"message",
    L"method", L"middle", L"might", L"military", L"million", L"mind", L"minute",
    L"miss", L"model", L"modern", L"moment", L"money", L"month", L"more", L"morning",
    L"most", L"mother", L"mouse", L"mouth", L"move", L"movement", L"movie", L"much",
    L"music", L"must", L"my", L"myself", L"name", L"nation", L"national", L"natural",
    L"nature", L"near", L"nearly", L"necessary", L"need", L"network", L"never", L"new",
    L"news", L"next", L"nice", L"night", L"nine", L"no", L"none", L"nor", L"north",
    L"not", L"note", L"nothing", L"notice", L"now", L"number", L"object", L"occur",
    L"of", L"off", L"offer", L"office", L"often", L"oh", L"oil", L"ok", L"okay", L"old",
    L"on", L"once", L"one", L"only", L"onto", L"open", L"operation", L"opportunity",
    L"option", L"or", L"order", L"organization", L"other", L"others", L"our", L"out",
    L"outside", L"over", L"own", L"page", L"paint", L"paper", L"parent", L"part",
    L"particular", L"partner", L"party", L"pass", L"password", L"past", L"path",
    L"patient", L"pattern", L"pay", L"peace", L"people", L"per", L"perform", L"perhaps",
    L"period", L"person", L"personal", L"phone", L"photo", L"physical", L"pick",
    L"picture", L"piece", L"place", L"plan", L"plant", L"play", L"player", L"please",
    L"point", L"police", L"policy", L"political", L"poor", L"popular", L"population",
    L"position", L"positive", L"possible", L"power", L"practice", L"prepare", L"present",
    L"president", L"press", L"pressure", L"pretty", L"prevent", L"price", L"private",
    L"probably", L"problem", L"process", L"produce", L"product", L"professional",
    L"professor", L"program", L"project", L"property", L"protect", L"prove", L"provide",
    L"public", L"pull", L"purpose", L"push", L"put", L"quality", L"question", L"quickly",
    L"quite", L"race", L"radio", L"raise", L"range", L"rate", L"rather", L"reach",
    L"read", L"ready", L"real", L"reality", L"realize", L"really", L"reason", L"receive",
    L"recent", L"recently", L"recognize", L"record", L"red", L"reduce", L"reflect",
    L"region", L"relate", L"relationship", L"religious", L"remain", L"remember",
    L"remove", L"report", L"represent", L"require", L"research", L"resource", L"respond",
    L"response", L"rest", L"result", L"return", L"reveal", L"rich", L"right", L"rise",
    L"risk", L"road", L"rock", L"role", L"room", L"rule", L"run", L"safe", L"same",
    L"save", L"say", L"scene", L"school", L"science", L"scientist", L"score", L"screen",
    L"search", L"season", L"seat", L"second", L"section", L"security", L"see", L"seek",
    L"seem", L"sell", L"send", L"senior", L"sense", L"series", L"serious", L"serve",
    L"service", L"set", L"setting", L"seven", L"several", L"sex", L"shake", L"share",
    L"she", L"shoot", L"short", L"shot", L"should", L"shoulder", L"show", L"side",
    L"sign", L"significant", L"similar", L"simple", L"simply", L"since", L"sing",
    L"single", L"sister", L"sit", L"site", L"situation", L"six", L"size", L"skill",
    L"skin", L"small", L"smile", L"so", L"social", L"society", L"software", L"soldier",
    L"some", L"somebody", L"someone", L"something", L"sometimes", L"son", L"song",
    L"soon", L"sorry", L"sort", L"sound", L"source", L"south", L"space", L"speak",
    L"special", L"specific", L"speech", L"spend", L"sport", L"spring", L"staff",
    L"stage", L"stand", L"standard", L"star", L"start", L"state", L"statement",
    L"station", L"stay", L"step", L"still", L"stock", L"stop", L"store", L"story",
    L"strategy", L"street", L"strong", L"structure", L"student", L"study", L"stuff",
    L"style", L"subject", L"success", L"successful", L"such", L"suddenly", L"suffer",
    L"suggest", L"summer", L"support", L"sure", L"surface", L"system", L"table",
    L"take", L"talk", L"task", L"tax", L"teach", L"teacher", L"team", L"technology",
    L"television", L"tell", L"ten", L"term", L"test", L"text", L"than", L"thank",
    L"thanks", L"that", L"the", L"their", L"them", L"themselves", L"then", L"theory",
    L"there", L"these", L"they", L"thing", L"think", L"third", L"this", L"those",
    L"though", L"thought", L"thousand", L"threat", L"three", L"through", L"throw",
    L"thus", L"time", L"to", L"today", L"together", L"tomorrow", L"tonight", L"too",
    L"top", L"total", L"touch", L"toward", L"town", L"trade", L"traditional", L"training",
    L"travel", L"treat", L"tree", L"trial", L"trip", L"trouble", L"true", L"truth",
    L"try", L"turn", L"two", L"type", L"under", L"understand", L"unit", L"until", L"up",
    L"upon", L"us", L"use", L"user", L"usually", L"value", L"various", L"very",
    L"victim", L"view", L"violence", L"visit", L"voice", L"vote", L"wait", L"walk",
    L"wall", L"want", L"war", L"was", L"watch", L"water", L"way", L"we", L"weapon",
    L"wear", L"week", L"weight", L"welcome", L"well", L"went", L"were", L"west",
    L"what", L"whatever", L"when", L"where", L"whether", L"which", L"while", L"white",
    L"who", L"whole", L"whom", L"whose", L"why", L"wide", L"wife", L"will", L"win",
    L"wind", L"window", L"wish", L"with", L"within", L"without", L"woman", L"women",
    L"wonder", L"word", L"work", L"worker", L"world", L"worry", L"would", L"write",
    L"writer", L"wrong", L"yeah", L"year", L"yes", L"yesterday", L"yet", L"you",
    L"young", L"your", L"yourself", L"lol", L"omg", L"btw", L"imo", L"idk", L"asap",
    L"github", L"gitlab", L"cmake", L"cursor", L"switch", L"layout", L"keyboard",
    // ВЭД-аббревиатуры (cdx-group.ru)
    L"awb", L"cmr", L"msds", L"tir",
    // Компьютерные и IT-термины
    L"ip", L"os", L"db", L"vm", L"ui", L"ux", L"io", L"ai", L"ml", L"id", L"sd", L"hd",
    L"pc", L"lm", L"vpn", L"dsh", L"ssh", L"ftp", L"tcp", L"udp", L"dns", L"url", L"uri",
    L"api", L"sdk", L"ide", L"cli", L"gui", L"cpu", L"gpu", L"ram", L"rom", L"ssd", L"hdd",
    L"usb", L"pci", L"sql", L"xml", L"css", L"php", L"cmd", L"exe", L"dll", L"sys", L"bat",
    L"gif", L"png", L"jpg", L"mp3", L"mp4", L"avi", L"mkv", L"pdf", L"doc", L"xls", L"zip",
    L"rar", L"iso", L"img", L"tmp", L"cfg", L"ini", L"reg", L"nat", L"lan", L"wan", L"mac",
    L"arp", L"ssl", L"tls", L"rdp", L"vnc", L"smb", L"nfs", L"gpt", L"mbr", L"atx", L"psu",
    L"oem", L"msi", L"kvm", L"ups", L"nas", L"san", L"lcd", L"led", L"vga", L"dvi", L"dpi",
    L"ips", L"cdn", L"cms", L"crm", L"erp", L"seo", L"ttl", L"qos", L"sla", L"kpi", L"roi",
    L"ocr", L"csv", L"apk",
    L"html", L"http", L"json", L"smtp", L"imap", L"ldap", L"sata", L"nvme", L"pcie", L"bios",
    L"uefi", L"raid", L"ntfs", L"hdmi", L"webp", L"uuid", L"guid", L"grpc", L"saml", L"csrf",
    L"jpeg", L"tiff", L"flac",
    // Спорт
    L"fifa", L"uefa", L"fiba", L"fia", L"nba", L"nhl", L"khl", L"mls", L"atp", L"wta",
    L"mma", L"ufc", L"wada", L"var", L"mvp",
    // Военное дело
    L"nato", L"pow", L"sam", L"rpg", L"ied", L"wmd", L"sas", L"swat", L"cia", L"fbi",
    L"nsa", L"kgb", L"icbm",
    // Наука (физика/химия)
    L"dna", L"rna", L"atp", L"uv", L"ir", L"ph",
    // Единицы измерения
    L"kg", L"km", L"mm", L"cm", L"dm", L"nm", L"ml", L"mg", L"hz", L"khz", L"mhz", L"ghz",
    L"kw", L"mw", L"gw", L"kj", L"mj", L"cal", L"kcal", L"pa", L"kpa", L"hpa", L"mpa",
    L"psi", L"kv", L"mv", L"ma", L"ka", L"ohm", L"gb", L"mb", L"kb", L"tb", L"pb",
    L"ms", L"us", L"ns", L"fps", L"ppi", L"bpm", L"rpm", L"mph",
    // Интернет-сленг и соцсети
    L"vk", L"tg", L"wa", L"ig", L"fb", L"tt", L"dm", L"pm", L"imho", L"tbh",
    // Игры и медиа
    L"npc", L"mmo", L"rpg", L"pvp", L"pve", L"moba", L"rts", L"tbs", L"dlc", L"rng",
    L"hp", L"mp", L"xp", L"afk", L"cd", L"cs", L"midi", L"wav", L"ogg", L"aac",
    // География/страны
    L"usa", L"uk", L"eu", L"un", L"uae", L"ussr", L"cis",
    // Авто и транспорт
    L"abs", L"esp", L"srs", L"obd", L"vin", L"suv", L"atv", L"cvt", L"rwd", L"fwd", L"awd",
    L"tdi", L"tsi", L"egr", L"dpf", L"ecu", L"tpms", L"atf", L"gps", L"icao", L"iata",
    L"ils", L"atc", L"vor",
    // Медицина: психология и диагностика
    L"ptsd", L"adhd", L"ocd", L"asd", L"bmi", L"cpr",
    // Химия и материалы
    L"pvc", L"hdpe", L"ldpe", L"pet", L"ptfe",
    // Электроника и embedded
    L"pwm", L"rgb", L"spi", L"uart", L"jtag", L"gpio", L"oled", L"dac", L"adc", L"rtc", L"pll",
    // Программирование
    L"oop", L"mvc", L"mvvm", L"orm", L"crud", L"dom", L"bom", L"jsx", L"tsx", L"scss", L"wasm",
    // Безопасность/ИБ
    L"xss", L"ddos", L"mitm", L"ids", L"siem", L"waf", L"pki",
    // Стандарты/сертификация
    L"iec", L"ansi",
    // Бизнес, HR, торговля
    L"hr", L"okr", L"iban", L"upc", L"sku", L"ean", L"gdpr",
};

constexpr const wchar_t* kEnglishShort[] = {
    L"am", L"an", L"as", L"at", L"be", L"by", L"do", L"go", L"he", L"hi", L"if", L"in",
    L"is", L"it", L"me", L"my", L"no", L"of", L"ok", L"on", L"or", L"so", L"to", L"up",
    L"us", L"we",
};

constexpr const wchar_t* kRussian[] = {
    L"без", L"более", L"больше", L"будет", L"буду", L"будем", L"будете", L"будешь",
    L"будто", L"быть", L"важно", L"вам", L"вас", L"вдруг", L"ведь", L"вечер", L"вид",
    L"видеть", L"вниз", L"вовсе", L"воздух", L"война", L"вокруг", L"вообще", L"вопрос",
    L"восем", L"восемь", L"вот", L"впрочем", L"время", L"все", L"всегда", L"всего",
    L"всех", L"всю", L"вся", L"второй", L"вчера", L"вы", L"выбор", L"выглядит",
    L"высокий", L"вышел", L"где", L"главный", L"глаз", L"глаза", L"говорить", L"говорят",
    L"год", L"года", L"году", L"голова", L"голос", L"город", L"городе", L"гость",
    L"готов", L"готово", L"группа", L"давай", L"давать", L"давно", L"даже", L"далее",
    L"далеко", L"данные", L"дать", L"два", L"две", L"дверь", L"дворец", L"дело",
    L"день", L"деньги", L"для", L"договор", L"должен", L"должна", L"должно", L"дом",
    L"дома", L"дорога", L"достаточно", L"дочь", L"друг", L"другое", L"другой",
    L"думать", L"его", L"ее", L"если", L"есть", L"еще", L"жалко", L"жаль", L"ждать",
    L"же", L"жена", L"женщина", L"жизнь", L"жить", L"завтра", L"зачем", L"здесь",
    L"знать", L"значит", L"знаю", L"и", L"игра", L"идея", L"идти", L"из", L"или",
    L"именно", L"иметь", L"имя", L"иначе", L"иногда", L"искать", L"искусство",
    L"использовать", L"история", L"итак", L"их", L"кабинет", L"каждый", L"как",
    L"какая", L"какие", L"какое", L"какой", L"кажется", L"картина", L"квартира",
    L"книга", L"код", L"когда", L"конец", L"конечно", L"который", L"кроме", L"круто",
    L"кто", L"куда", L"ладно", L"легко", L"ли", L"либо", L"лицо", L"лишь", L"лучше",
    L"любить", L"любой", L"люди", L"мало", L"мама", L"между", L"меня", L"место",
    L"минута", L"мир", L"мне", L"много", L"мог", L"могла", L"могло", L"могу",
    L"мое", L"мой", L"может", L"можно", L"момент", L"москва", L"мочь", L"моя", L"мы",
    L"надо", L"назад", L"название", L"найти", L"например", L"народ", L"начать",
    L"начало", L"наш", L"наша", L"наше", L"наши", L"небо", L"него", L"нее", L"нельзя",
    L"немного", L"необходимо", L"несколько", L"нет", L"нибудь", L"никогда", L"никто",
    L"ничего", L"но", L"новый", L"нога", L"номер", L"нормально", L"ночь", L"ну",
    L"нужно", L"нужен", L"о", L"оба", L"обычно", L"один", L"однако", L"однажды",
    L"ожидать", L"ок", L"окно", L"около", L"он", L"она", L"они", L"оно", L"опять",
    L"особенно", L"остаться", L"ответить", L"отец", L"оттуда", L"очень", L"папа",
    L"первый", L"перед", L"писать", L"письмо", L"план", L"плохо", L"по", L"победа",
    L"погода", L"под", L"подумать", L"пожалуйста", L"пока", L"показать", L"получить",
    L"помнить", L"понял", L"поняла", L"понятно", L"пора", L"после", L"последний",
    L"потому", L"почему", L"почти", L"поэтому", L"правда", L"право", L"представить",
    L"прежде", L"привет", L"прийти", L"пример", L"принять", L"проблема", L"просто",
    L"против", L"процесс", L"прямо", L"путь", L"пять", L"работа", L"работать", L"рад",
    L"ради", L"раз", L"разве", L"развитие", L"разговор", L"ранний", L"ребенок",
    L"результат", L"решение", L"решить", L"россия", L"рука", L"руки", L"русский",
    L"ряд", L"рядом", L"сам", L"сама", L"сами", L"самый", L"свет", L"свое", L"свой",
    L"своя", L"сделать", L"себе", L"себя", L"сегодня", L"сейчас", L"семья", L"сердце",
    L"сказать", L"сколько", L"скоро", L"слишком", L"слово", L"случай", L"смотреть",
    L"сначала", L"снова", L"собой", L"совсем", L"согласен", L"солнце", L"сомнение",
    L"сообщение", L"сорок", L"спасибо", L"спрашивать", L"сразу", L"среди", L"стал",
    L"стала", L"стать", L"статья", L"сторона", L"стоять", L"страна", L"страх",
    L"строить", L"стул", L"суд", L"судьба", L"счет", L"сюда", L"такой", L"там",
    L"твой", L"твоя", L"твое", L"текст", L"тело", L"тем", L"теперь", L"тебя", L"то",
    L"тогда", L"того", L"тоже", L"той", L"только", L"том", L"тому", L"тот", L"точно",
    L"три", L"ту", L"туда", L"тут", L"ты", L"уже", L"улица", L"увидеть", L"утро",
    L"уходить", L"файл", L"фильм", L"хорошо", L"хотеть", L"хоть", L"хотя", L"хочу",
    L"царь", L"цвет", L"цел", L"цель", L"час", L"часто", L"часть", L"человек", L"чем",
    L"через", L"черный", L"четыре", L"число", L"что", L"чтобы", L"чуть", L"шаг",
    L"шесть", L"школа", L"это", L"этого", L"этой", L"этом", L"этот", L"эту", L"я",
    L"язык", L"ясно", L"лол", L"ага", L"угу", L"щас", L"норм", L"спс",
    L"раскладка", L"клавиатура", L"переключить", L"настройка", L"приложение",
    L"тумблер", L"будни", L"нумерация",
    // Города
    L"москва", L"новосибирск", L"екатеринбург", L"казань", L"челябинск", L"самара",
    L"омск", L"уфа", L"красноярск", L"воронеж", L"пермь", L"волгоград", L"краснодар",
    L"саратов", L"тюмень", L"тольятти", L"ижевск", L"барнаул", L"ульяновск", L"иркутск",
    L"хабаровск", L"ярославль", L"владивосток", L"махачкала", L"томск", L"оренбург",
    L"кемерово", L"новокузнецк", L"рязань", L"астрахань", L"пенза", L"липецк", L"киров",
    L"чебоксары", L"балашиха", L"калининград", L"тула", L"курск", L"севастополь", L"сочи",
    L"ставрополь", L"тверь", L"магнитогорск", L"иваново", L"брянск", L"белгород", L"сургут",
    L"владимир", L"архангельск", L"чита", L"смоленск", L"курган", L"волжский", L"орел",
    L"череповец", L"вологда", L"саранск", L"мурманск", L"якутск", L"тамбов", L"грозный",
    L"кострома", L"петрозаводск", L"новороссийск", L"химки", L"подольск", L"люберцы",
    L"мытищи", L"красногорск", L"королев", L"одинцово", L"домодедово", L"туапсе", L"анапа",
    L"геленджик", L"нальчик", L"владикавказ", L"майкоп", L"элиста", L"биробиджан",
    L"магадан", L"норильск", L"нижнекамск", L"альметьевск", L"дзержинск", L"орск",
    L"ангарск", L"братск", L"сыктывкар", L"волгодонск", L"шахты", L"новочеркасск",
    L"петербург", L"новгород", L"челны", L"ростов", L"набережные", L"тагил", L"санкт",
    L"улан", L"удэ",
    // Мировые города, порты, аэропорты
    L"лондон", L"париж", L"берлин", L"мадрид", L"рим", L"милан", L"неаполь", L"венеция",
    L"барселона", L"лиссабон", L"амстердам", L"брюссель", L"вена", L"прага", L"варшава",
    L"бухарест", L"софия", L"афины", L"стокгольм", L"осло", L"копенгаген", L"хельсинки",
    L"дублин", L"рейкьявик", L"цюрих", L"женева", L"мюнхен", L"франкфурт", L"гамбург",
    L"штутгарт", L"кельн", L"дюссельдорф", L"лион", L"марсель", L"турин", L"генуя",
    L"валенсия", L"севилья", L"порту", L"стамбул", L"анкара", L"каир", L"александрия",
    L"дамаск", L"бейрут", L"багдад", L"тегеран", L"иерусалим", L"дубай", L"доха", L"кувейт",
    L"маскат", L"пекин", L"шанхай", L"гонконг", L"тайбэй", L"токио", L"осака", L"киото",
    L"нагоя", L"сеул", L"пхеньян", L"ханой", L"бангкок", L"сингапур", L"джакарта",
    L"манила", L"дели", L"мумбаи", L"бангалор", L"калькутта", L"ченнаи", L"карачи",
    L"лахор", L"дакка", L"ташкент", L"самарканд", L"алматы", L"астана", L"тбилиси",
    L"ереван", L"киев", L"минск", L"кишинев", L"вашингтон", L"чикаго", L"бостон", L"сиэтл",
    L"майами", L"хьюстон", L"даллас", L"атланта", L"денвер", L"филадельфия", L"детройт",
    L"торонто", L"ванкувер", L"монреаль", L"оттава", L"калгари", L"мехико", L"гавана",
    L"богота", L"лима", L"кито", L"сантьяго", L"бразилиа", L"канберра", L"сидней",
    L"мельбурн", L"брисбен", L"перт", L"окленд", L"веллингтон", L"касабланка", L"алжир",
    L"тунис", L"триполи", L"лагос", L"найроби", L"аккра", L"йоханнесбург", L"кейптаун",
    L"претория", L"роттердам", L"антверпен", L"нинбо", L"пусан", L"циндао", L"хитроу",
    L"гатвик", L"схипхол", L"барахас", L"пулково", L"кольцово", L"толмачево", L"храброво",
    L"платов", L"курумоч", L"пашковский", L"рощино", L"внуково", L"шереметьево", L"орли",
    L"будапешт", L"хошимин", L"пхукет", L"баку",
    // ВЭД-аббревиатуры (cdx-group.ru)
    L"тн", L"аил", L"асп", L"вчу", L"вэд", L"гатт", L"гост", L"дсс", L"дтс", L"дул",
    L"еас", L"еаэс", L"елс", L"ескд", L"ест", L"кэк", L"нво", L"ндс", L"нпа",
    L"нтф", L"опи", L"пдт", L"пкр", L"ркт", L"рови", L"рчц", L"рэс", L"свх",
    L"сгр", L"ссс", L"сур", L"сэз", L"уил",
    // Частые аббревиатуры: государство, медицина, образование, инженерия, быт
    L"фнс", L"фсб", L"мвд", L"мчс", L"цик", L"оон", L"снг", L"вто", L"еэк",
    L"фсин", L"фомс", L"пфр", L"фсс", L"коап", L"гимс",
    L"мрт", L"экг", L"узи", L"днк", L"рнк", L"вич", L"спид", L"орви", L"орз",
    L"цнс", L"жкт", L"мкб", L"нии", L"пцр", L"ивл", L"зож", L"лфк", L"бад",
    L"фап", L"хобл",
    L"егэ", L"огэ", L"гиа", L"вуз", L"ссуз", L"фгос", L"нир", L"дпо", L"пту",
    L"бжд", L"гвэ", L"умк",
    L"снип", L"жби", L"эом", L"кмд", L"тэп", L"ппр", L"скс", L"асу", L"чпу",
    L"кип", L"сапр", L"пуэ", L"овик", L"мдс",
    L"фио", L"жкх", L"гмо", L"ооо", L"оао", L"зао", L"пао", L"нко", L"мрот",
    L"ндфл", L"омс", L"инн", L"огрн", L"кпп", L"егрн", L"азс", L"мфц", L"загс",
    L"мкад", L"дтп", L"пдд", L"гбо", L"трц", L"кбк", L"бик",
    // Финансы и банки
    L"унк", L"сбп", L"дбо", L"рко", L"ркц", L"пко", L"абс", L"офз", L"окпо",
    L"пиф", L"нпф", L"иис", L"мфо", L"мфк", L"кпк", L"асв", L"вэб", L"дмс",
    L"нпд", L"псн", L"усн", L"осно", L"есхн", L"енвд", L"мсфо", L"рсбу", L"пбу",
    L"фсбу", L"цфа", L"мвф", L"ебрр", L"ммвб", L"ртс", L"гко", L"мбк", L"репо",
    L"ндпи", L"енс", L"енп", L"ккт", L"офд", L"гис", L"нкц", L"бки",
    // Таможенные термины
    L"дт", L"тд", L"тк", L"тс", L"тп", L"пд", L"эд", L"эп",
    L"фтс", L"гтд", L"мдп", L"ктс", L"кдт", L"рту", L"цэд", L"тпо", L"зтк",
    L"оэз", L"кэп", L"эдо", L"тпп", L"мапп",
    // Региональные таможенные управления и специализированные таможни
    L"цту", L"сзту", L"юту", L"скту", L"уту", L"сту", L"двту", L"цэт", L"цат",
    // Административное правонарушение
    L"ап",
    // Компьютерные и IT-термины
    L"ос", L"пк", L"бд", L"иб", L"ит", L"ии", L"цп", L"озу", L"пзу", L"бп", L"ибп", L"мфу",
    L"бфп", L"арм", L"аис", L"ис", L"сэд", L"эцп", L"скзи", L"ооп", L"инс", L"эвм", L"лвс",
    L"субд", L"впн", L"веб", L"софт", L"юзер", L"хост",
    // Спорт
    L"фк", L"хк", L"бк", L"рфс", L"рпл", L"фнл", L"пфл", L"фхр", L"кхл", L"нхл", L"мхл",
    L"вхл", L"нба", L"уефа", L"фифа", L"мок", L"окр", L"цска", L"мма", L"гто", L"мс", L"кмс",
    L"чм", L"че", L"чр", L"ои", L"лч", L"ле", L"сш",
    // Военное дело
    L"вс", L"св", L"вдв", L"вкс", L"вмф", L"рвсн", L"пво", L"про", L"зрк", L"зрпк",
    L"пзрк", L"бпла", L"сво", L"гсм", L"рэб", L"рхбз", L"мто", L"ттх", L"кп", L"нп",
    L"ак", L"свд", L"рпг", L"рпк", L"пкм", L"агс", L"птур", L"птрк", L"бтр", L"бмп",
    L"бмд", L"брдм", L"рсзо", L"сау", L"зсу", L"отрк", L"мбр", L"впк", L"опк", L"втс",
    L"кб", L"окб", L"нпо", L"гш", L"гру", L"свр", L"фсо", L"вч",
    // Наука (физика/химия)
    L"эдс", L"кпд", L"си", L"атф", L"мкт", L"ото", L"ик", L"уф", L"нч", L"свч", L"кв",
    L"укв", L"ацп", L"цап", L"ачх", L"фчх", L"кз", L"сгс", L"вак", L"бак", L"оияи",
    L"церн", L"хит", L"эпр", L"ямр",
    // Единицы измерения
    L"кг", L"км", L"мм", L"см", L"дм", L"нм", L"мл", L"мг", L"гц", L"кгц", L"мгц", L"ггц",
    L"вт", L"квт", L"мвт", L"дж", L"кдж", L"кал", L"ккал", L"па", L"кпа", L"мпа",
    L"кв", L"мв", L"ма", L"ом", L"ком", L"мом", L"гб", L"мб", L"кб", L"тб", L"пб",
    L"мс", L"мкс", L"нс", L"мин", L"сек", L"сут", L"га",
    // Право/юридическое
    L"гк", L"ук", L"нк", L"ск", L"зк", L"жк", L"вк", L"лк", L"гпк", L"упк", L"апк",
    L"кас", L"кс", L"вас", L"еспч", L"фссп", L"фз", L"фкз", L"юл", L"фл", L"ип", L"ао",
    L"орд", L"орм", L"сорм", L"сизо", L"уд", L"кдн", L"пдн",
    // Интернет-сленг и соцсети
    L"вк", L"тг", L"ва", L"иг", L"фб", L"ют", L"тт", L"дс", L"лс", L"чс", L"чсв", L"хз",
    L"хд", L"имхо", L"пс", L"ппкс", L"тб", L"омг", L"рофл", L"кек", L"афк", L"пж",
    L"кмк", L"зы", L"др", L"бб",
    // Игры и медиа
    L"нпс", L"ммо", L"рпг", L"фпс", L"пвп", L"пве", L"моба", L"ртс", L"длс", L"рнг",
    L"хп", L"мп", L"кд", L"кс", L"тв", L"сми", L"нло",
    // География/страны
    L"рф", L"ес", L"оаэ", L"сша", L"кнр", L"кндр", L"ссср", L"юар", L"фрг", L"гдр",
    // Авто и транспорт
    L"двс", L"эбу", L"акпп", L"мкпп", L"тнвд", L"дпс", L"ржд",
    // Недвижимость, земля, ЖКХ
    L"дду", L"бти", L"гкн", L"зу", L"ижс", L"снт", L"днп", L"лпх", L"сро", L"пзз",
    L"гпзу", L"жск", L"тсж", L"одн",
    // Медицина: психология и диагностика
    L"птср", L"сдвг", L"окр", L"зпр", L"дцп", L"сма", L"рас", L"сд", L"чмт", L"онмк",
    L"ибс", L"имт", L"ад", L"чсс", L"чдд", L"слр", L"орит",
    // Химия, материалы, экология
    L"пвх", L"пнд", L"пвд", L"пэт", L"пп", L"абс", L"пдк", L"пдв", L"оопт", L"оос",
    // Еда, питание
    L"бжу", L"кбжу", L"ттк",
    // Электроника
    L"шим",
    // Медиа и госорганы
    L"тасс", L"риа", L"есиа", L"смэв", L"фиас",
    // Сельское хозяйство
    L"кфх",
    // Госорганы и надзор
    L"рпн", L"рсхн", L"ртн", L"рзн", L"цб",
    // Госуслуги
    L"рпгу", L"епгу", L"пгу",
    // Соцзащита и занятость
    L"сзн", L"цзн", L"сфр",
    // Госзакупки
    L"нмцк", L"окпд", L"еис", L"кру", L"рнп",
    // Логистика, маркетплейсы, торговля
    L"тлц", L"пвз", L"чз",
    // Образование (доп.)
    L"впр", L"овз",
    // Медицина (доп.)
    L"смп", L"сиз",
    // Религия
    L"рпц",
    // Глаголы качать/скачать (в словаре частотности этот ряд отсутствовал)
    L"качать", L"качаю", L"качаешь", L"качает", L"качаем", L"качаете", L"качают",
    L"качай", L"качайте", L"качал", L"качала", L"качало", L"качали", L"качание",
    L"скачать", L"скачаю", L"скачаешь", L"скачает", L"скачаем", L"скачаете", L"скачают",
    L"скачай", L"скачайте", L"скачал", L"скачала", L"скачало", L"скачали",
    L"скачивать", L"скачиваю", L"скачиваешь", L"скачивает", L"скачиваем", L"скачиваете",
    L"скачивают", L"скачивай", L"скачивайте", L"скачивание", L"скачивания", L"скачиваний",
    L"подкачать", L"перекачать", L"докачать", L"раскачать", L"выкачать", L"накачать",
    L"закачать", L"откачать", L"прокачать", L"вкачать",
};

constexpr const wchar_t* kRussianShort[] = {
    L"бы", L"во", L"вы", L"да", L"до", L"же", L"за", L"из", L"им", L"их", L"ли", L"на",
    L"не", L"ни", L"ну", L"об", L"ок", L"он", L"от", L"по", L"то", L"ты", L"уж", L"мы",
    L"ей", L"ею", L"ах", L"ох", L"эх", L"юг", L"яд", L"ум", L"ус", L"та", L"ту",
};

// Impossible bigrams from xneur (GPL-2.0): share/languages/{en,ru}/proto
// https://github.com/linuxbuh/xneur
constexpr const wchar_t* kEnglishProto[] = {
    L"bq", L"cj", L"cx", L"dx", L"fq", L"fv", L"fx", L"fz", L"gx", L"hx", L"jb", L"jd",
    L"jf", L"jh", L"jl", L"jm", L"jp", L"jq", L"jt", L"jv", L"jw", L"jx", L"jz", L"kx",
    L"kz", L"mx", L"mz", L"pq", L"px", L"qc", L"qd", L"qe", L"qf", L"qg", L"qh", L"qj",
    L"qk", L"ql", L"qm", L"qn", L"qo", L"qp", L"qs", L"qv", L"qx", L"qy", L"qz", L"sx",
    L"tq", L"tx", L"vc", L"vf", L"vj", L"vm", L"vp", L"vq", L"vw", L"vx", L"vz", L"wq",
    L"wv", L"wx", L"xd", L"xj", L"xk", L"yq", L"zf", L"zj", L"zx",
};

constexpr const wchar_t* kRussianProto[] = {
    L"аъ", L"аы", L"аь", L"бй", L"вй", L"гй", L"гх", L"гц", L"гщ", L"гъ", L"гы", L"гь",
    L"гя", L"дй", L"еъ", L"еы", L"еь", L"жй", L"жх", L"жщ", L"жы", L"жя", L"зй", L"зх",
    L"зщ", L"иъ", L"иы", L"иь", L"йй", L"йъ", L"йы", L"йь", L"йэ", L"йё", L"кй", L"кщ",
    L"къ", L"кя", L"лй", L"лъ", L"мй", L"мъ", L"нй", L"оъ", L"оы", L"оь", L"пг", L"пж",
    L"пз", L"пй", L"пъ", L"рй", L"сй", L"тй", L"уъ", L"уы", L"уь", L"фж", L"фй", L"фх",
    L"фц", L"фъ", L"фэ", L"хй", L"хы", L"хю", L"хя", L"хё", L"цж", L"цй", L"цф", L"цх",
    L"цч", L"цщ", L"цъ", L"ць", L"цэ", L"ця", L"цё", L"чг", L"чз", L"чй", L"чп", L"чф",
    L"чщ", L"чъ", L"чы", L"чэ", L"чю", L"чя", L"шг", L"шд", L"шж", L"шз", L"шй", L"шш",
    L"шщ", L"шъ", L"шы", L"шэ", L"шя", L"щб", L"щг", L"щд", L"щж", L"щз", L"щй", L"щк",
    L"щл", L"щп", L"щс", L"щт", L"щф", L"щх", L"щц", L"щч", L"щш", L"щщ", L"щъ", L"щы",
    L"щэ", L"щю", L"щя", L"ъа", L"ъб", L"ъв", L"ъг", L"ъд", L"ъж", L"ъз", L"ъи", L"ъй",
    L"ък", L"ъл", L"ъм", L"ън", L"ъо", L"ъп", L"ър", L"ъс", L"ът", L"ъу", L"ъф", L"ъх",
    L"ъц", L"ъч", L"ъш", L"ъщ", L"ъъ", L"ъы", L"ъь", L"ъэ", L"ыа", L"ыо", L"ыф", L"ыъ",
    L"ыы", L"ыь", L"ыэ", L"ыю", L"ыё", L"ьа", L"ьй", L"ьр", L"ьу", L"ьъ", L"ьы", L"ьь",
    L"эа", L"эе", L"эи", L"эч", L"эщ", L"эъ", L"эы", L"эь", L"ээ", L"эю", L"эё", L"юу",
    L"юъ", L"юы", L"юь", L"яа", L"яъ", L"яы", L"яь", L"яэ", L"яё", L"ёа", L"ёе", L"ёи",
    L"ёй", L"ёо", L"ёу", L"ёф", L"ёъ", L"ёы", L"ёь", L"ёэ", L"ёю", L"ёя", L"ёё",
};

template <std::size_t N>
[[nodiscard]] std::unordered_set<std::wstring> make_set(const wchar_t* const (&words)[N]) {
    std::unordered_set<std::wstring> set;
    set.reserve(N);
    for (const wchar_t* word : words) {
        set.emplace(word);
    }
    return set;
}

[[nodiscard]] bool contains(const std::unordered_set<std::wstring>& set, const std::wstring& word) {
    return set.find(word) != set.end();
}

std::unordered_set<std::wstring> g_extra_en;
std::unordered_set<std::wstring> g_extra_ru;
std::unordered_set<std::wstring> g_exceptions;
WordIndex g_en_index;
WordIndex g_ru_index;
bool g_indexes_ready = false;
LayoutDetector::BehaviorOptions g_behavior{};

void ensure_indexes() {
    if (g_indexes_ready) {
        return;
    }
    for (const wchar_t* word : kEnglish) {
        g_en_index.add(word);
    }
    for (const wchar_t* word : kEnglishShort) {
        g_en_index.add(word);
    }
    for (const wchar_t* word : kRussian) {
        g_ru_index.add(word);
    }
    for (const wchar_t* word : kRussianShort) {
        g_ru_index.add(word);
    }
    g_en_index.finalize();
    g_ru_index.finalize();
    g_indexes_ready = true;
}

[[nodiscard]] WordIndex& index_for(Translator::Layout layout) {
    ensure_indexes();
    return (layout == Translator::Layout::Ru) ? g_ru_index : g_en_index;
}

[[nodiscard]] const std::unordered_set<std::wstring>& extra_for(Translator::Layout layout) {
    return (layout == Translator::Layout::Ru) ? g_extra_ru : g_extra_en;
}

[[nodiscard]] bool extra_has_prefix(const std::unordered_set<std::wstring>& extra, std::wstring_view prefix) {
    for (const auto& word : extra) {
        if (word.size() >= prefix.size() && word.compare(0, prefix.size(), prefix.data(), prefix.size()) == 0) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] const std::unordered_set<std::wstring>& english_proto() {
    static const auto set = make_set(kEnglishProto);
    return set;
}

[[nodiscard]] const std::unordered_set<std::wstring>& russian_proto() {
    static const auto set = make_set(kRussianProto);
    return set;
}

[[nodiscard]] std::wstring proto_core(std::wstring_view text) {
    std::wstring core;
    core.reserve(text.size());
    for (const wchar_t ch : text) {
        if (is_latin(ch) || is_cyrillic(ch)) {
            core.push_back(proto_fold_char(ch));
        }
    }
    return core;
}

[[nodiscard]] std::wstring fold_token(std::wstring_view text) {
    std::wstring folded;
    folded.reserve(text.size());
    for (const wchar_t ch : text) {
        folded.push_back(proto_fold_char(ch));
    }
    return folded;
}

[[nodiscard]] bool starts_with(std::wstring_view text, std::wstring_view prefix) noexcept {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

[[nodiscard]] bool contains_text(std::wstring_view text, std::wstring_view needle) noexcept {
    return text.find(needle) != std::wstring_view::npos;
}

// Counts impossible bigrams from the language's proto list.
// A word containing several such bigrams is very likely gibberish (for
// example, text typed in the wrong layout).
[[nodiscard]] int impossible_bigram_hits(std::wstring_view word, Translator::Layout layout) {
    const auto& proto = (layout == Translator::Layout::Ru) ? russian_proto() : english_proto();
    int hits = 0;
    for (std::size_t i = 0; i + 1 < word.size(); ++i) {
        const std::wstring bigram{word[i], word[i + 1]};
        if (contains(proto, bigram)) {
            ++hits;
        }
    }
    return hits;
}

[[nodiscard]] bool has_impossible_bigram(const std::wstring& core, Translator::Layout layout) {
    return impossible_bigram_hits(core, layout) > 0;
}

[[nodiscard]] bool looks_like_ipv4(std::wstring_view text) noexcept {
    int dots = 0;
    int group = 0;
    for (const wchar_t ch : text) {
        if (ch == L'.') {
            if (group == 0) {
                return false;
            }
            ++dots;
            group = 0;
            continue;
        }
        if (ch < L'0' || ch > L'9') {
            return false;
        }
        ++group;
        if (group > 3) {
            return false;
        }
    }
    return dots == 3 && group > 0;
}

[[nodiscard]] bool looks_like_mac(std::wstring_view text) noexcept {
    if (text.size() != 17) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        const wchar_t ch = text[i];
        if ((i + 1) % 3 == 0) {
            if (ch != L':') {
                return false;
            }
        } else {
            const bool hex = (ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'f') ||
                             (ch >= L'A' && ch <= L'F');
            if (!hex) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] bool matches_xneur_exception(std::wstring_view text, Translator::Layout layout) {
    const std::wstring folded = fold_token(text);
    const std::wstring core = letter_core(text);

    if (layout == Translator::Layout::En) {
        if (starts_with(folded, L"http") || starts_with(folded, L"ftp") || starts_with(folded, L"www")) {
            return true;
        }
        if (contains_text(folded, L"xneur") || looks_like_ipv4(text) || looks_like_mac(text)) {
            return true;
        }
    }

    if (layout == Translator::Layout::Ru) {
        if (core == L"а" || core == L"в" || core == L"и" || core == L"к" || core == L"о" ||
            core == L"у" || core == L"я" || core == L"ну") {
            return true;
        }
        if (contains_text(folded, L".рф")) {
            return true;
        }
    }

    return false;
}

[[nodiscard]] bool matches_user_exception(std::wstring_view text) {
    const std::wstring folded = fold_token(text);
    const std::wstring core = letter_core(text);
    return contains(g_exceptions, folded) || (!core.empty() && contains(g_exceptions, core));
}

[[nodiscard]] bool is_known(const std::wstring& word, Translator::Layout layout) {
    return contains(extra_for(layout), word) || index_for(layout).contains(word);
}

[[nodiscard]] bool is_common_short_russian(const std::wstring& word) {
    static const auto set = make_set(kRussianShort);
    return contains(set, word);
}

// Russian letters that live on punctuation keys appear in the English layout as
// ; : [ ] { } < > ` ~ . Seeing one inside a Latin token is a strong sign the text
// was typed in the wrong layout (e.g. ":jubyf" -> "Жогина", "j,]trn" -> "объект").
// The comma/period/apostrophe (б/ю/э) are ignored in the middle/end because they
// are common English punctuation, but a correct English token never STARTS with
// them, so a leading one is an unambiguous wrong-layout signal (",hennj" -> "брутто").
[[nodiscard]] bool has_russian_key_symbol(std::wstring_view text) noexcept {
    if (!text.empty()) {
        switch (text.front()) {
        case L',':
        case L'.':
        case L'\'':
            return true;
        default:
            break;
        }
    }
    for (const wchar_t ch : text) {
        switch (ch) {
        case L';':
        case L':':
        case L'[':
        case L'{':
        case L']':
        case L'}':
        case L'<':
        case L'>':
        case L'`':
        case L'~':
            return true;
        default:
            break;
        }
    }
    return false;
}

// Any-length prefix check (used by the symmetric guard for short terms).
[[nodiscard]] bool dictionary_has_prefix(const std::wstring& prefix, Translator::Layout layout) {
    if (prefix.empty()) {
        return false;
    }
    if (extra_has_prefix(extra_for(layout), prefix)) {
        return true;
    }
    return index_for(layout).has_prefix(prefix);
}

[[nodiscard]] bool is_dictionary_prefix(const std::wstring& prefix, Translator::Layout layout) {
    if (prefix.size() < 3) {
        return false;
    }
    return dictionary_has_prefix(prefix, layout);
}

[[nodiscard]] bool looks_like_url_or_email(std::wstring_view text) noexcept {
    bool has_at = false;
    bool has_colon = false;
    bool has_slash = false;
    bool has_dot = false;
    int digits = 0;
    int letters = 0;

    for (const wchar_t ch : text) {
        has_at = has_at || (ch == L'@');
        has_colon = has_colon || (ch == L':');
        has_slash = has_slash || (ch == L'/' || ch == L'\\');
        has_dot = has_dot || (ch == L'.');
        digits += static_cast<int>(ch >= L'0' && ch <= L'9');
        letters += static_cast<int>(is_latin(ch) || is_cyrillic(ch));
    }

    if (has_at || (has_colon && has_slash)) {
        return true;
    }

    if (has_dot && letters >= 3) {
        const auto folded = letter_core(text);
        static constexpr const wchar_t* kTlds[] = {
            L"com", L"net", L"org", L"ru", L"io", L"dev", L"app", L"info", L"edu",
        };
        for (const wchar_t* tld : kTlds) {
            const std::wstring suffix = tld;
            if (folded.size() > suffix.size() &&
                folded.compare(folded.size() - suffix.size(), suffix.size(), suffix) == 0) {
                return true;
            }
        }
    }

    return letters >= 6 && digits >= 3 && digits * 2 >= letters;
}

[[nodiscard]] std::wstring executable_directory() {
#ifdef _WIN32
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }
    std::wstring dir = path;
#else
    char path[4096]{};
    const ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0) {
        return {};
    }
    std::wstring dir = utf8_to_wide(std::string(path, static_cast<std::size_t>(length)));
#endif
    const auto slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return {};
    }
    dir.resize(slash);
    return dir;
}

[[nodiscard]] wchar_t path_separator() noexcept {
#ifdef _WIN32
    return L'\\';
#else
    return L'/';
#endif
}

[[nodiscard]] std::wstring dictionary_directory() {
#ifdef _WIN32
    wchar_t value[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"SWAPLY_DICT_DIR", value, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        return value;
    }
    const std::wstring base = executable_directory();
    if (base.empty()) {
        return {};
    }
    return base + L"\\dict";
#else
    if (const char* value = std::getenv("SWAPLY_DICT_DIR"); value != nullptr && *value != '\0') {
        return utf8_to_wide(value);
    }
    std::vector<std::wstring> candidates;
    const std::wstring base = executable_directory();
    if (!base.empty()) {
        candidates.push_back(base + L"/dict");
    }
    candidates.push_back(L"/usr/local/share/swaply/dict");
    candidates.push_back(L"/usr/share/swaply/dict");
    candidates.push_back(L"dict");
    for (const auto& dir : candidates) {
        if (access(wide_to_utf8(dir).c_str(), R_OK) == 0) {
            return dir;
        }
    }
    return candidates.front();
#endif
}

}  // namespace

bool LayoutDetector::is_technical_token(std::wstring_view text) noexcept {
    return looks_like_url_or_email(text);
}

void LayoutDetector::load_bundled_dictionaries() {
    ensure_indexes();

    const std::wstring dir = dictionary_directory();
    if (dir.empty()) {
        return;
    }

    const wchar_t sep = path_separator();
    const bool en = g_en_index.load_utf8_file(dir + sep + L"en.txt");
    const bool ru = g_ru_index.load_utf8_file(dir + sep + L"ru.txt");
    if (en || ru) {
        g_en_index.finalize();
        g_ru_index.finalize();
    }
    static_cast<void>(Triggers::load_file(dir + sep + L"triggers-en.txt", Translator::Layout::En));
    static_cast<void>(Triggers::load_file(dir + sep + L"triggers-ru.txt", Translator::Layout::Ru));
}

void LayoutDetector::set_behavior_options(const BehaviorOptions& options) noexcept {
    g_behavior = options;
}

LayoutDetector::BehaviorOptions LayoutDetector::behavior_options() noexcept {
    return g_behavior;
}

void LayoutDetector::set_user_words(const std::vector<std::string>& extra_en, const std::vector<std::string>& extra_ru) {
    g_extra_en.clear();
    g_extra_ru.clear();
    for (const auto& word : extra_en) {
        const std::wstring core = letter_core(utf8_to_wide(word));
        if (!core.empty()) {
            g_extra_en.insert(core);
        }
    }
    for (const auto& word : extra_ru) {
        const std::wstring core = letter_core(utf8_to_wide(word));
        if (!core.empty()) {
            g_extra_ru.insert(core);
        }
    }
}

void LayoutDetector::set_exceptions(const std::vector<std::string>& words) {
    g_exceptions.clear();
    for (const auto& word : words) {
        const std::wstring wide = utf8_to_wide(word);
        const std::wstring folded = fold_token(wide);
        const std::wstring core = letter_core(wide);
        if (!folded.empty()) {
            g_exceptions.insert(folded);
        }
        if (!core.empty()) {
            g_exceptions.insert(core);
        }
    }
}

bool LayoutDetector::is_exception_word(std::wstring_view text, Translator::Layout layout) {
    if (layout == Translator::Layout::Other) {
        layout = Translator::infer_layout(text);
    }
    return matches_user_exception(text) || matches_xneur_exception(text, layout);
}

bool LayoutDetector::is_word_prefix(std::wstring_view text, Translator::Layout layout) {
    if (layout == Translator::Layout::Other) {
        layout = Translator::infer_layout(text);
    }
    return is_dictionary_prefix(letter_core(text), layout);
}

namespace {

[[nodiscard]] bool is_hyphen(wchar_t ch) noexcept {
    return ch == L'-' || ch == L'\u2013' || ch == L'\u2014';
}

[[nodiscard]] std::vector<std::wstring_view> split_hyphen(std::wstring_view text) {
    std::vector<std::wstring_view> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!is_hyphen(text[i])) {
            continue;
        }
        if (i > start) {
            parts.push_back(text.substr(start, i - start));
        }
        start = i + 1;
    }
    if (start < text.size()) {
        parts.push_back(text.substr(start));
    }
    return parts;
}

[[nodiscard]] bool looks_like_inflected_word(const std::wstring& core, Translator::Layout layout) {
    if (core.size() < 6) {
        return false;
    }
    std::size_t stem = std::min(core.size(), static_cast<std::size_t>(8));
    while (stem >= 6) {
        if (is_dictionary_prefix(core.substr(0, stem), layout)) {
            return true;
        }
        --stem;
    }
    return false;
}

// A capitalized letter is normal only at the start of a word. Uppercase letters
// in the middle come from shifted punctuation keys and cannot form the intended
// lowercase Russian word (for example "it>" -> "шеЮ" is not "шею").
[[nodiscard]] bool has_displaced_upper_cyrillic(std::wstring_view text) {
    bool seen_letter = false;
    for (const wchar_t ch : text) {
        const bool upper = (ch >= L'А' && ch <= L'Я') || ch == L'Ё';
        const bool lower = (ch >= L'а' && ch <= L'я') || ch == L'ё';
        if (!upper && !lower) {
            continue;
        }
        if (upper && seen_letter) {
            return true;
        }
        seen_letter = true;
    }
    return false;
}

// Russian letters that live on punctuation keys appear in the English layout as
// ; : [ ] { } < > ` ~ . A Latin core that happens to be a valid English word
// ("to" in "to`", "let" in "le[t") must not hide the symbol signal when the
// punctuation keys spell a real Russian word ("ещё", "духе").
// An apostrophe inside a word is normally English punctuation ("don't"), so it
// is a weaker signal: it only overrides a known English word when the converted
// text is an exact known Russian word ("r'ib" -> "кэши").
[[nodiscard]] bool wrong_layout_by_symbols(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source) {
    if (source != Translator::Layout::En) {
        return false;
    }
    const bool strong_symbol = has_russian_key_symbol(typed);
    const bool has_apostrophe = typed.find(L'\'') != std::wstring_view::npos;
    if (!strong_symbol && !has_apostrophe) {
        return false;
    }
    const std::wstring typed_core = letter_core(typed);
    const std::wstring converted_core = letter_core(converted);
    if (typed_core.empty() || converted_core == typed_core) {
        return false;
    }
    const bool typed_known = is_known(typed_core, Translator::Layout::En);
    if (strong_symbol) {
        if (!typed_known) {
            return true;
        }
    } else if (!typed_known) {
        // Let the normal detector handle unknown Latin cores.
        return false;
    }
    if (has_displaced_upper_cyrillic(converted)) {
        return false;
    }
    // The backtick key produces ё. Require the exact dictionary spelling so
    // that a stray trailing backtick ("her`" -> "рукё") does not turn into a
    // pseudo-word via ё→е folding ("руке").
    if (converted.find(L'ё') != std::wstring::npos ||
        converted.find(L'Ё') != std::wstring::npos) {
        if (!index_for(Translator::Layout::Ru).contains_exact(converted)) {
            return false;
        }
    }
    if (!strong_symbol) {
        return is_known(converted_core, Translator::Layout::Ru);
    }
    return is_known(converted_core, Translator::Layout::Ru) ||
           looks_like_inflected_word(converted_core, Translator::Layout::Ru) ||
           is_dictionary_prefix(converted_core, Translator::Layout::Ru);
}

// Standalone single-letter words per language. A lone letter is switched only
// when it is a word in the opposite layout but not in the current one, so the
// Russian particles а/в/и/к/о/с/у/я are corrected from a wrong layout while
// correct input and the English words "a"/"i" are left alone.
[[nodiscard]] bool is_single_letter_word(wchar_t ch, Translator::Layout layout) noexcept {
    if (layout == Translator::Layout::Ru) {
        switch (ch) {
        case L'а':
        case L'в':
        case L'и':
        case L'к':
        case L'о':
        case L'с':
        case L'у':
        case L'я':
            return true;
        default:
            return false;
        }
    }
    return ch == L'a' || ch == L'i';
}

// Abbreviated initials such as "И.И." (Иван Иванович) or "I.I." must never be
// corrected: single letters separated by dots.
[[nodiscard]] bool is_initial_token(std::wstring_view text) noexcept {
    int letters = 0;
    bool previous_letter = false;
    bool has_dot = false;
    for (const wchar_t ch : text) {
        if (is_latin(ch) || is_cyrillic(ch)) {
            if (previous_letter) {
                return false;
            }
            ++letters;
            previous_letter = true;
        } else if (ch == L'.') {
            has_dot = true;
            previous_letter = false;
        } else {
            return false;
        }
    }
    return has_dot && letters >= 2;
}

[[nodiscard]] bool is_upper_letter(wchar_t ch) noexcept {
    return (ch >= L'A' && ch <= L'Z') || (ch >= L'А' && ch <= L'Я') || ch == L'Ё';
}

[[nodiscard]] bool is_lower_letter(wchar_t ch) noexcept {
    return (ch >= L'a' && ch <= L'z') || (ch >= L'а' && ch <= L'я') || ch == L'ё';
}

[[nodiscard]] bool is_all_caps_word(std::wstring_view text) noexcept {
    int letters = 0;
    int upper = 0;
    for (const wchar_t ch : text) {
        if (is_latin(ch) || is_cyrillic(ch)) {
            ++letters;
            if (is_upper_letter(ch)) {
                ++upper;
            }
        }
    }
    return letters >= 2 && upper == letters;
}

[[nodiscard]] bool looks_like_secret_token_impl(std::wstring_view text) noexcept {
    if (text.size() < 8) {
        return false;
    }
    int lower = 0;
    int upper = 0;
    int digits = 0;
    int symbols = 0;
    for (const wchar_t ch : text) {
        if (is_lower_letter(ch)) {
            ++lower;
        } else if (is_upper_letter(ch)) {
            ++upper;
        } else if (ch >= L'0' && ch <= L'9') {
            ++digits;
        } else if (ch >= 0x20 && ch != 0x7F) {
            ++symbols;
        }
    }
    int classes = 0;
    classes += lower > 0 ? 1 : 0;
    classes += upper > 0 ? 1 : 0;
    classes += digits > 0 ? 1 : 0;
    classes += symbols > 0 ? 1 : 0;
    return classes >= 3 && (digits > 0 || symbols > 0);
}

[[nodiscard]] bool normalize_two_upper(std::wstring_view text, std::wstring& out) {
    if (text.size() < 3) {
        return false;
    }
    std::size_t letters = 0;
    bool first_upper = false;
    bool second_upper = false;
    bool rest_lower = true;
    std::wstring result;
    result.reserve(text.size());
    for (const wchar_t ch : text) {
        if (!(is_latin(ch) || is_cyrillic(ch))) {
            return false;
        }
        if (letters == 0) {
            first_upper = is_upper_letter(ch);
        } else if (letters == 1) {
            second_upper = is_upper_letter(ch);
        } else if (!is_lower_letter(ch)) {
            rest_lower = false;
        }
        ++letters;
        if (letters == 1) {
            result.push_back(is_lower_letter(ch) ? static_cast<wchar_t>(ch - L'a' + L'A') : ch);
            if (ch >= L'а' && ch <= L'я') {
                result.back() = static_cast<wchar_t>(ch - L'а' + L'А');
            } else if (ch == L'ё') {
                result.back() = L'Ё';
            }
        } else {
            result.push_back(is_upper_letter(ch) ? static_cast<wchar_t>(ch - L'A' + L'a') : ch);
            if (ch >= L'А' && ch <= L'Я') {
                result.back() = static_cast<wchar_t>(ch - L'А' + L'а');
            } else if (ch == L'Ё') {
                result.back() = L'ё';
            }
        }
    }
    if (letters < 3 || !first_upper || !second_upper || !rest_lower) {
        return false;
    }
    // Second character must become lower-case too.
    const wchar_t second = result[1];
    if (second >= L'A' && second <= L'Z') {
        result[1] = static_cast<wchar_t>(second - L'A' + L'a');
    } else if (second >= L'А' && second <= L'Я') {
        result[1] = static_cast<wchar_t>(second - L'А' + L'а');
    } else if (second == L'Ё') {
        result[1] = L'ё';
    }
    out = std::move(result);
    return true;
}

[[nodiscard]] bool normalize_inverted_case(
    std::wstring_view text,
    bool caps_lock_active,
    std::wstring& out) {
    if (!caps_lock_active || text.size() < 3) {
        return false;
    }
    std::size_t letters = 0;
    bool first_lower = false;
    bool rest_upper = true;
    std::wstring result;
    result.reserve(text.size());
    for (const wchar_t ch : text) {
        if (!(is_latin(ch) || is_cyrillic(ch))) {
            return false;
        }
        if (letters == 0) {
            first_lower = is_lower_letter(ch);
        } else if (!is_upper_letter(ch)) {
            rest_upper = false;
        }
        ++letters;
        wchar_t lower = ch;
        if (ch >= L'A' && ch <= L'Z') {
            lower = static_cast<wchar_t>(ch - L'A' + L'a');
        } else if (ch >= L'А' && ch <= L'Я') {
            lower = static_cast<wchar_t>(ch - L'А' + L'а');
        } else if (ch == L'Ё') {
            lower = L'ё';
        }
        result.push_back(lower);
    }
    if (letters < 3 || !first_lower || !rest_upper) {
        return false;
    }
    out = std::move(result);
    return true;
}

[[nodiscard]] bool should_switch_atom(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source,
    std::size_t min_length) {
    if (source == Translator::Layout::Other) {
        source = Translator::infer_layout(typed);
    }

    if (LayoutDetector::is_technical_token(typed) || LayoutDetector::is_technical_token(converted)) {
        return false;
    }

    if (is_initial_token(typed) || is_initial_token(converted)) {
        return false;
    }

    const std::wstring typed_core = letter_core(typed);
    const std::wstring converted_core = letter_core(converted);
    if (typed_core.empty() || typed_core == converted_core) {
        return false;
    }

    const RuleDecision rule = RuleEngine::evaluate(typed, converted);
    if (rule == RuleDecision::Keep) {
        return false;
    }
    if (rule == RuleDecision::Convert && typed_core.size() >= min_length) {
        return true;
    }

    if (g_behavior.dont_convert_capitals && is_all_caps_word(typed)) {
        return false;
    }

    if (g_behavior.ignore_password_like_tokens &&
        (looks_like_secret_token_impl(typed) || looks_like_secret_token_impl(converted))) {
        return false;
    }

    if (matches_user_exception(typed) || matches_xneur_exception(typed, source)) {
        return false;
    }

    if (wrong_layout_by_symbols(typed, converted, source)) {
        return true;
    }

    const auto target = Translator::opposite(source);

    // After a delimiter: if the typed word has impossible bigrams in its own
    // language while the other layout gives a real/plausible word, switch even
    // when the typed string happens to be listed in a noisy frequency dictionary.
    if (typed_core.size() >= 3 && has_impossible_bigram(typed_core, source) &&
        !has_impossible_bigram(converted_core, target) &&
        (is_known(converted_core, target) || looks_like_inflected_word(converted_core, target) ||
         is_dictionary_prefix(converted_core, target))) {
        return true;
    }

    if (typed_core.size() == 1 && converted_core.size() == 1) {
        return is_single_letter_word(converted_core[0], target) &&
               !is_single_letter_word(typed_core[0], source);
    }

    const bool allow_short = typed_core.size() == 2 && min_length <= 3;
    if (typed_core.size() < min_length && !allow_short) {
        return false;
    }

    if (matches_xneur_exception(converted, target)) {
        return true;
    }

    const bool typed_known = is_known(typed_core, source);
    const bool converted_known = is_known(converted_core, target) ||
                                 looks_like_inflected_word(converted_core, target);
    if (typed_known) {
        // A rare English homograph must not block a Russian word that is far
        // more frequent (for example, "tot" -> "еще" / "to`" -> "ещё"). Only
        // override when the typed token is a plain word from the frequency
        // lists and the Russian word is at least 40x more frequent.
        if (source == Translator::Layout::En && target == Translator::Layout::Ru &&
            typed.size() == typed_core.size() && is_known(converted_core, target)) {
            const int typed_rank = index_for(source).rank_of(typed_core);
            const int converted_rank = index_for(target).rank_of(converted_core);
            if (typed_rank > 0 && converted_rank > 0 && converted_rank * 40 <= typed_rank) {
                return true;
            }
        }
        return false;
    }
    if (converted_known) {
        // Symmetric guard for two-letter targets only: do not switch into a short
        // term while the typed text is still an in-progress word of its own
        // language. Three-letter targets are not guarded: almost any Latin trigram
        // is a prefix of some rare word ("ult" -> "ultimate", "nen" -> "nene"),
        // which blocked frequent Russian words such as "где" and "тут". Very common
        // two-letter Russian words (из, вы, да, ...) are exempt for the same reason.
        const bool allow_common_short =
            typed_core.size() == 2 && target == Translator::Layout::Ru &&
            is_common_short_russian(converted_core);
        if (!allow_common_short && converted_core.size() <= 2 &&
            dictionary_has_prefix(typed_core, source)) {
            return false;
        }
        return true;
    }

    const bool typed_prefix = is_dictionary_prefix(typed_core, source);
    const bool converted_prefix = is_dictionary_prefix(converted_core, target) ||
                                  looks_like_inflected_word(converted_core, target);
    if (typed_core.size() >= min_length) {
        if (typed_prefix && !converted_prefix) {
            return false;
        }
        if (!typed_prefix && converted_prefix) {
            return true;
        }
    }

    // Proto bigrams only break ties between plausible dictionary prefixes. For
    // two strings that are not even prefixes of any known word, bigrams alone
    // produce too many false conversions of names, codes and gibberish.
    if (!typed_prefix && !converted_prefix) {
        return false;
    }
    const std::wstring typed_proto = proto_core(typed);
    const std::wstring converted_proto = proto_core(converted);
    if (typed_proto.size() < 4) {
        return false;
    }

    const int typed_hits = impossible_bigram_hits(typed_proto, source);
    const int converted_hits = impossible_bigram_hits(converted_proto, target);
    if (typed_core.size() >= 8 && typed_hits >= 1 && converted_hits == 0) {
        return true;
    }
    return typed_hits >= 2 && converted_hits == 0;
}

[[nodiscard]] bool should_switch_internal(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source,
    std::size_t min_length) {
    if (source == Translator::Layout::Other) {
        source = Translator::infer_layout(typed);
    }
    if (LayoutDetector::is_technical_token(typed) || LayoutDetector::is_technical_token(converted)) {
        return false;
    }
    if (is_initial_token(typed) || is_initial_token(converted)) {
        return false;
    }

    const std::wstring typed_core_whole = letter_core(typed);
    const std::wstring converted_core_whole = letter_core(converted);
    if (typed_core_whole.empty() || typed_core_whole == converted_core_whole) {
        return false;
    }

    const RuleDecision whole_rule = RuleEngine::evaluate(typed, converted);
    if (whole_rule == RuleDecision::Keep) {
        return false;
    }
    if (whole_rule == RuleDecision::Convert && typed_core_whole.size() >= min_length) {
        return true;
    }
    if (g_behavior.dont_convert_capitals && is_all_caps_word(typed)) {
        return false;
    }
    if (g_behavior.ignore_password_like_tokens &&
        (looks_like_secret_token_impl(typed) || looks_like_secret_token_impl(converted))) {
        return false;
    }

    if (should_switch_atom(typed, converted, source, min_length)) {
        return true;
    }

    const auto typed_parts = split_hyphen(typed);
    const auto converted_parts = split_hyphen(converted);
    if (typed_parts.size() < 2 || typed_parts.size() != converted_parts.size()) {
        return false;
    }

    bool any_switch = false;
    for (std::size_t i = 0; i < typed_parts.size(); ++i) {
        const std::wstring typed_core = letter_core(typed_parts[i]);
        if (typed_core.empty()) {
            continue;
        }
        const RuleDecision part_rule = RuleEngine::evaluate(typed_parts[i], converted_parts[i]);
        if (part_rule == RuleDecision::Keep) {
            return false;
        }
        if (part_rule == RuleDecision::Convert && typed_core.size() >= min_length) {
            any_switch = true;
            continue;
        }
        if (is_known(typed_core, source == Translator::Layout::Other
                                     ? Translator::infer_layout(typed)
                                     : source)) {
            return false;
        }
        if (should_switch_atom(typed_parts[i], converted_parts[i], source, min_length)) {
            any_switch = true;
        }
    }
    return any_switch;
}

[[nodiscard]] bool should_switch_early_internal(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source,
    std::size_t min_length) {
    if (source == Translator::Layout::Other) {
        source = Translator::infer_layout(typed);
    }

    if (LayoutDetector::is_technical_token(typed) || LayoutDetector::is_technical_token(converted)) {
        return false;
    }
    if (is_initial_token(typed) || is_initial_token(converted)) {
        return false;
    }

    const std::wstring typed_core = letter_core(typed);
    const std::wstring converted_core = letter_core(converted);
    if (typed_core.empty() || typed_core == converted_core) {
        return false;
    }

    const RuleDecision rule = RuleEngine::evaluate(typed, converted);
    if (rule == RuleDecision::Keep) {
        return false;
    }
    if (rule == RuleDecision::Convert && typed_core.size() >= min_length) {
        return true;
    }

    if (g_behavior.dont_convert_capitals && is_all_caps_word(typed)) {
        return false;
    }
    if (g_behavior.ignore_password_like_tokens &&
        (looks_like_secret_token_impl(typed) || looks_like_secret_token_impl(converted))) {
        return false;
    }

    if (matches_user_exception(typed) || matches_xneur_exception(typed, source)) {
        return false;
    }

    if (wrong_layout_by_symbols(typed, converted, source)) {
        return true;
    }

    if (typed_core.size() < min_length) {
        return false;
    }

    const auto target = Translator::opposite(source);
    if (matches_xneur_exception(converted, target)) {
        return true;
    }
    if (is_known(typed_core, source)) {
        return false;
    }

    const bool target_known = converted_core.size() >= min_length && is_known(converted_core, target);
    if (!Triggers::has(typed_core, source)) {
        // Backward-compatible fallback when no curated trigger list is loaded.
        if (!target_known) {
            return false;
        }
        if (dictionary_has_prefix(typed_core, source)) {
            return false;
        }
        return true;
    }

    if (converted_core.size() < min_length) {
        return false;
    }
    if (dictionary_has_prefix(typed_core, source)) {
        return false;
    }
    return target_known || dictionary_has_prefix(converted_core, target);
}

}  // namespace

bool LayoutDetector::looks_like_secret_token(std::wstring_view text) noexcept {
    return looks_like_secret_token_impl(text);
}

LayoutDetector::WordDecision LayoutDetector::decide(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source,
    std::size_t min_length,
    bool auto_actions,
    bool caps_lock_active,
    bool early) {
    WordDecision decision;
    decision.output = std::wstring(typed);
    if (!auto_actions) {
        return decision;
    }

    decision.switch_layout = early
                                 ? should_switch_early_internal(typed, converted, source, min_length)
                                 : should_switch_internal(typed, converted, source, min_length);

    const std::wstring_view provisional = decision.switch_layout ? converted : typed;
    decision.output = std::wstring(provisional);

    std::wstring normalized;
    if (g_behavior.fix_two_upper_letters && normalize_two_upper(provisional, normalized)) {
        decision.correction = CaseCorrection::TwoUpperLetters;
        decision.output = std::move(normalized);
    } else if (g_behavior.fix_inverted_case &&
               normalize_inverted_case(provisional, caps_lock_active, normalized)) {
        decision.correction = CaseCorrection::InvertedCase;
        decision.output = std::move(normalized);
    }
    decision.rewrite_case = decision.output != provisional;
    return decision;
}

bool LayoutDetector::should_switch(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source,
    std::size_t min_length) {
    return decide(typed, converted, source, min_length, true, false, false).switch_layout;
}

bool LayoutDetector::should_switch_early(
    std::wstring_view typed,
    std::wstring_view converted,
    Translator::Layout source,
    std::size_t min_length) {
    return decide(typed, converted, source, min_length, true, false, true).switch_layout;
}
