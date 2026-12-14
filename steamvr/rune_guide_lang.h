#pragma once
// The runeword guide in the game's own language (owner 2026-12-14: "make it current language
// dependent. I mean whole thing").
//
// Two sources. The game's text - runeword names and bonus lines, rune, gem and skill names, socket
// bonuses, rolled bonuses' wording - comes from the game's own string tables: Setup writes it for
// every language into rune_guide_text.tsv beside the plugin (steamvr/prepare_collection.py,
// guide_text). The guide's own labels (buttons, headings, hints, item type names) are translated
// below, one row per English text. The language is the game's: the plugin reads a few item-runes
// strings through the loader's localization service and picks the language whose texts match
// (vr/gamestate.cpp, ReadGuideLanguage). Without the file, or before the language is known, the
// guide is in English. Fonts: the painter's embedded Latin fonts, DirectWrite falls back to the
// system's for Cyrillic and CJK; Locale() names the language for that fallback.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <istream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace framevr::runeguide::lang {
enum Language : int { enUS, deDE, esES, esMX, frFR, itIT, jaJP, koKR, plPL, ptBR, ruRU, zhCN, zhTW, Count };
inline constexpr const char* Codes[Count] = {"enUS", "deDE", "esES", "esMX", "frFR", "itIT", "jaJP",
                                             "koKR", "plPL", "ptBR", "ruRU", "zhCN", "zhTW"};
inline constexpr const wchar_t* Locales[Count] = {L"en-us", L"de-de", L"es-es", L"es-mx", L"fr-fr", L"it-it", L"ja-jp",
                                                  L"ko-kr", L"pl-pl", L"pt-br", L"ru-ru", L"zh-cn", L"zh-tw"};
// The game's language as last detected (enUS until then); written on the UI thread, read anywhere.
inline std::atomic<int> current{enUS};
inline int Current() {
    const int l = current.load(std::memory_order_relaxed);
    return l >= 0 && l < Count ? l : enUS;
}
inline const wchar_t* Locale() { return Locales[Current()]; }
inline int FromCode(std::string_view code) {
    for (int l = 0; l < Count; ++l)
        if (code == Codes[l]) return l;
    return -1;
}

// rune_guide_text.tsv: '# probes k1 k2 ...', then language TAB key TAB text.
struct GameText {
    std::vector<std::string> probes;
    std::array<std::unordered_map<std::string, std::string>, Count> by;
    size_t lines = 0;
    bool Parse(std::istream& in) {
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("# probes", 0) == 0) {
                probes.clear();
                size_t at = 8;
                while (at < line.size()) {
                    while (at < line.size() && line[at] == ' ') ++at;
                    const size_t end = std::min(line.find(' ', at), line.size());
                    if (end > at) probes.emplace_back(line.substr(at, end - at));
                    at = end;
                }
                continue;
            }
            if (line.empty() || line[0] == '#') continue;
            const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
            if (b == std::string::npos) continue;
            const int l = FromCode(std::string_view(line).substr(0, a));
            if (l < 0) continue;
            by[size_t(l)][line.substr(a + 1, b - a - 1)] = line.substr(b + 1);
            ++lines;
        }
        return lines > 0;
    }
    // The language whose probe texts best match these (the game's texts for probes, in order): the most
    // equal, so a mod that renames one of them still leaves the rest to tell; -1 when none matches or two
    // languages with different texts match equally well.
    int Detect(const std::vector<std::string>& values) const {
        if (probes.empty() || values.size() != probes.size()) return -1;
        int best = -1, bestScore = 0;
        bool tied = false;
        for (int l = 0; l < Count; ++l) {
            const auto it = by[size_t(l)].find("probe");
            if (it == by[size_t(l)].end()) continue;
            int score = 0;
            size_t at = 0;
            for (size_t i = 0; i < values.size() && at <= it->second.size(); ++i) {
                const size_t end = std::min(it->second.find('\x1f', at), it->second.size());
                score += it->second.compare(at, end - at, values[i]) == 0 && !values[i].empty();
                at = end + 1;
            }
            if (score > bestScore) {
                best = l, bestScore = score, tied = false;
            } else if (score == bestScore && score > 0 && by[size_t(best)].at("probe") != it->second) {
                tied = true;   // two languages, different texts, equally close: no answer
            }
        }
        return tied ? -1 : best;
    }
};
// Loaded once, on the UI thread, then only read: never freed, so a reader's pointer stays good.
inline std::atomic<const GameText*> loaded{nullptr};
inline const GameText* Load(const std::filesystem::path& file) {
    if (const auto* text = loaded.load()) return text;
    std::ifstream in(file, std::ios::binary);
    auto* text = new GameText;
    if (!in || !text->Parse(in)) {
        delete text;
        return nullptr;
    }
    loaded.store(text);
    return text;
}
// The game's text for a key in the current language, else in English from the file; null without either.
inline const std::string* Game(const std::string& key) {
    const auto* text = loaded.load();
    if (!text) return nullptr;
    for (const int l : {Current(), int(enUS)}) {
        const auto& map = text->by[size_t(l)];
        if (const auto it = map.find(key); it != map.end() && !it->second.empty()) return &it->second;
    }
    return nullptr;
}
inline std::string Game(const std::string& key, std::string_view fallback) {
    const auto* text = Game(key);
    return text ? *text : std::string(fallback);
}

// The guide's own labels: English, then deDE esES esMX frFR itIT jaJP koKR plPL ptBR ruRU zhCN zhTW.
struct Phrase {
    const char* en;
    const char* t[Count - 1];
};
inline constexpr Phrase Phrases[] = {
    {"Runewords",{"Runenwörter","Palabras rúnicas","Palabras rúnicas","Mots runiques","Parole runiche","ルーンワード","룬어","Słowa runiczne","Palavras rúnicas","Рунные слова","符文之语","符文之語"}},
    {"Choose a rune",{"Rune wählen","Elige una runa","Elige una runa","Choisir une rune","Scegli una runa","ルーンを選択","룬 선택","Wybierz runę","Escolha uma runa","Выберите руну","选择符文","選擇符文"}},
    {"Close",{"Schließen","Cerrar","Cerrar","Fermer","Chiudi","閉じる","닫기","Zamknij","Fechar","Закрыть","关闭","關閉"}},
    {"Back to list",{"Zur Liste","Volver a la lista","Volver a la lista","Retour à la liste","Torna all'elenco","リストに戻る","목록으로","Wróć do listy","Voltar à lista","К списку","返回列表","返回列表"}},
    {"Waiting for character",{"Warte auf Charakter","Esperando al personaje","Esperando al personaje","En attente du personnage","In attesa del personaggio","キャラクター待機中","캐릭터 대기 중","Czekam na postać","Aguardando personagem","Ожидание персонажа","等待角色","等待角色"}},
    {"Pin runeword",{"Runenwort anheften","Fijar palabra rúnica","Fijar palabra rúnica","Épingler le mot runique","Fissa parola runica","ルーンワードを固定","룬어 고정","Przypnij słowo runiczne","Fixar palavra rúnica","Закрепить слово","固定符文之语","固定符文之語"}},
    {"Unpin runeword",{"Runenwort lösen","Quitar palabra rúnica","Quitar palabra rúnica","Désépingler","Rimuovi parola runica","固定を解除","고정 해제","Odepnij słowo runiczne","Desafixar palavra rúnica","Открепить слово","取消固定","取消固定"}},
    {"Reset filters",{"Filter zurücksetzen","Restablecer filtros","Restablecer filtros","Réinitialiser les filtres","Azzera filtri","フィルターをリセット","필터 초기화","Wyczyść filtry","Redefinir filtros","Сбросить фильтры","重置筛选","重設篩選"}},
    {"Craftable",{"Herstellbar","Se puede crear","Se puede crear","Réalisable","Realizzabile","作成可能","제작 가능","Do wykonania","Pode criar","Можно создать","可制作","可製作"}},
    {"Missing one",{"Eine fehlt","Falta una","Falta una","Il en manque une","Ne manca una","あと1つ","1개 부족","Brak jednej","Falta uma","Не хватает одной","差一个","差一個"}},
    {"Pinned",{"Angeheftet","Fijadas","Fijadas","Épinglés","Fissate","固定済み","고정됨","Przypięte","Fixadas","Закреплённые","已固定","已固定"}},
    {"My level",{"Meine Stufe","Mi nivel","Mi nivel","Mon niveau","Il mio livello","自分のレベル","내 레벨","Mój poziom","Meu nível","Мой уровень","我的等级","我的等級"}},
    {"Level <= {0}",{"Stufe <= {0}","Nivel <= {0}","Nivel <= {0}","Niveau <= {0}","Livello <= {0}","レベル {0} 以下","레벨 {0} 이하","Poziom <= {0}","Nível <= {0}","Уровень <= {0}","等级 <= {0}","等級 <= {0}"}},
    {"All bases",{"Alle Basen","Todas las bases","Todas las bases","Toutes les bases","Tutte le basi","全ベース","모든 기본 아이템","Wszystkie bazy","Todas as bases","Все основы","所有底材","所有底材"}},
    {"Any sockets",{"Beliebige Sockel","Cualquier engarce","Cualquier engarce","Toutes châsses","Qualsiasi incavo","ソケット数指定なし","소켓 수 무관","Dowolne gniazda","Qualquer engaste","Любые гнёзда","任意孔数","任意孔數"}},
    {"{0} sockets",{"{0} Sockel","{0} engarces","{0} engarces","{0} châsses","{0} incavi","ソケット {0}","소켓 {0}개","Gniazda: {0}","{0} engastes","Гнёзд: {0}","{0} 孔","{0} 孔"}},
    {"1 socket",{"1 Sockel","1 engarce","1 engarce","1 châsse","1 incavo","ソケット 1","소켓 1개","1 gniazdo","1 engaste","1 гнездо","1 孔","1 孔"}},
    {"Any rune",{"Beliebige Rune","Cualquier runa","Cualquier runa","Toute rune","Qualsiasi runa","ルーン指定なし","모든 룬","Dowolna runa","Qualquer runa","Любая руна","任意符文","任意符文"}},
    {"Cube ready",{"Würfelbar","Listo en el cubo","Listo en el cubo","Prêt au cube","Pronto col cubo","キューブで作成可","큐브로 완성 가능","Gotowe w kostce","Pronto no cubo","Готово в кубе","方块可合成","方塊可合成"}},
    {"Cube plan",{"Würfelplan","Plan del cubo","Plan del cubo","Plan du cube","Piano del cubo","キューブ手順","큐브 계획","Plan kostki","Plano do cubo","План куба","方块计划","方塊計畫"}},
    {"Runeword bonuses",{"Runenwort-Boni","Bonificaciones de la palabra","Bonificaciones de la palabra","Bonus du mot runique","Bonus della parola runica","ルーンワード効果","룬어 효과","Premie słowa runicznego","Bônus da palavra rúnica","Свойства слова","符文之语加成","符文之語加成"}},
    {"Socketed runes",{"Gesockelte Runen","Runas engarzadas","Runas engarzadas","Runes serties","Rune incastonate","装着ルーン","장착된 룬","Runy w gniazdach","Runas engastadas","Руны в гнёздах","镶嵌的符文","鑲嵌的符文"}},
    {"Previous",{"Zurück","Anterior","Anterior","Précédent","Precedente","前へ","이전","Poprzednia","Anterior","Назад","上一个","上一個"}},
    {"Next",{"Weiter","Siguiente","Siguiente","Suivant","Successivo","次へ","다음","Następna","Próximo","Далее","下一个","下一個"}},
    {"Previous steps",{"Vorherige Schritte","Pasos anteriores","Pasos anteriores","Étapes précédentes","Passi precedenti","前の手順","이전 단계","Poprzednie kroki","Passos anteriores","Предыдущие шаги","上一步","上一步"}},
    {"Next steps",{"Nächste Schritte","Pasos siguientes","Pasos siguientes","Étapes suivantes","Passi successivi","次の手順","다음 단계","Następne kroki","Próximos passos","Следующие шаги","下一步","下一步"}},
    {"{0} of {1}",{"{0} von {1}","{0} de {1}","{0} de {1}","{0} sur {1}","{0} di {1}","{0} / {1}","{0} / {1}","{0} z {1}","{0} de {1}","{0} из {1}","{0} / {1}","{0} / {1}"}},
    {"Level {0}",{"Stufe {0}","Nivel {0}","Nivel {0}","Niveau {0}","Livello {0}","レベル {0}","레벨 {0}","Poziom {0}","Nível {0}","Уровень {0}","等级 {0}","等級 {0}"}},
    {"Could not save pins",{"Anheftungen nicht gespeichert","No se pudieron guardar las fijadas","No se pudieron guardar las fijadas","Épingles non enregistrées","Impossibile salvare le fissate","固定を保存できません","고정을 저장하지 못했습니다","Nie zapisano przypięć","Não foi possível salvar as fixadas","Не удалось сохранить закрепления","无法保存固定","無法儲存固定"}},
    {"Inventory and stash counts unavailable",{"Inventar- und Truhenbestand nicht verfügbar","Recuento de inventario y alijo no disponible","Conteo de inventario y alijo no disponible","Inventaire et coffre indisponibles","Conteggio di inventario e forziere non disponibile","所持品と収納箱の数を取得できません","소지품과 보관함 수량을 알 수 없음","Brak stanu ekwipunku i skrzyni","Contagem de inventário e baú indisponível","Нет данных об инвентаре и сундуке","无法读取物品栏和储藏箱数量","無法讀取物品欄和儲物箱數量"}},
    {"Use one recipe per transmutation. Quantities below are totals.",{"Ein Rezept pro Transmutation. Die Mengen sind Gesamtmengen.","Una receta por transmutación. Las cantidades son totales.","Una receta por transmutación. Las cantidades son totales.","Une recette par transmutation. Les quantités sont des totaux.","Una ricetta per trasmutazione. Le quantità sono totali.","1回の変換につきレシピ1つ。数量は合計です。","변환 1회에 조합법 1개. 수량은 합계입니다.","Jeden przepis na transmutację. Ilości są łączne.","Uma receita por transmutação. As quantidades são totais.","Один рецепт за превращение. Указаны общие количества.","每次转化使用一个配方。数量为总计。","每次轉化使用一個配方。數量為總計。"}},
    {"Inventory, Cube and stash",{"Inventar, Würfel und Truhe","Inventario, cubo y alijo","Inventario, cubo y alijo","Inventaire, cube et coffre","Inventario, cubo e forziere","所持品・キューブ・収納箱","소지품, 큐브, 보관함","Ekwipunek, kostka i skrzynia","Inventário, cubo e baú","Инвентарь, куб и сундук","物品栏、方块和储藏箱","物品欄、方塊和儲物箱"}},
    {"White = held",{"Weiß = vorhanden","Blanco = la tienes","Blanco = la tienes","Blanc = possédée","Bianco = posseduta","白 = 所持","흰색 = 보유","Biały = masz","Branco = possui","Белый = есть","白色 = 已有","白色 = 已有"}},
    {"Orange = the Cube can make it",{"Orange = der Würfel kann sie herstellen","Naranja = el cubo puede crearla","Naranja = el cubo puede crearla","Orange = le cube peut la créer","Arancione = il cubo può crearla","橙 = キューブで作成可","주황색 = 큐브로 제작 가능","Pomarańczowy = kostka ją zrobi","Laranja = o cubo pode criá-la","Оранжевый = можно сделать в кубе","橙色 = 方块可合成","橙色 = 方塊可合成"}},
    {"Red = missing",{"Rot = fehlt","Rojo = falta","Rojo = falta","Rouge = manquante","Rosso = mancante","赤 = 不足","빨간색 = 부족","Czerwony = brak","Vermelho = falta","Красный = нет","红色 = 缺少","紅色 = 缺少"}},
    {"Runes already needed for this word are reserved.",{"Für dieses Wort benötigte Runen sind reserviert.","Las runas que ya necesita esta palabra quedan reservadas.","Las runas que ya necesita esta palabra quedan reservadas.","Les runes déjà requises par ce mot sont réservées.","Le rune già richieste da questa parola sono riservate.","このワードに必要なルーンは確保済みです。","이 룬어에 필요한 룬은 따로 남겨 둡니다.","Runy potrzebne do tego słowa są zarezerwowane.","As runas já necessárias para esta palavra ficam reservadas.","Руны, уже нужные этому слову, зарезервированы.","此符文之语已需要的符文会被保留。","此符文之語已需要的符文會被保留。"}},
    {"Runeword catalog unavailable",{"Runenwortkatalog nicht verfügbar","Catálogo de palabras rúnicas no disponible","Catálogo de palabras rúnicas no disponible","Catalogue des mots runiques indisponible","Catalogo delle parole runiche non disponibile","ルーンワード一覧を読み込めません","룬어 목록을 불러올 수 없음","Katalog słów runicznych niedostępny","Catálogo de palavras rúnicas indisponível","Каталог рунных слов недоступен","符文之语目录不可用","符文之語目錄無法使用"}},
    {"No matches. Try resetting filters.",{"Keine Treffer. Filter zurücksetzen?","Sin resultados. Prueba a restablecer los filtros.","Sin resultados. Intenta restablecer los filtros.","Aucun résultat. Réinitialisez les filtres.","Nessun risultato. Prova ad azzerare i filtri.","該当なし。フィルターをリセットしてください。","결과 없음. 필터를 초기화해 보세요.","Brak wyników. Wyczyść filtry.","Nenhum resultado. Tente redefinir os filtros.","Ничего не найдено. Сбросьте фильтры.","没有结果。请尝试重置筛选。","沒有結果。請嘗試重設篩選。"}},
    {"Waiting for rune counts",{"Warte auf Runenbestand","Esperando el recuento de runas","Esperando el conteo de runas","En attente du compte des runes","In attesa del conteggio delle rune","ルーン数を待機中","룬 수량 대기 중","Czekam na stan run","Aguardando contagem de runas","Ожидание подсчёта рун","等待符文数量","等待符文數量"}},
    {"Word modifiers unavailable in this catalog",{"Wortboni fehlen in diesem Katalog","Este catálogo no tiene las bonificaciones","Este catálogo no tiene las bonificaciones","Bonus absents de ce catalogue","Bonus assenti in questo catalogo","この一覧には効果がありません","이 목록에는 효과가 없습니다","Brak premii słowa w tym katalogu","Bônus ausentes neste catálogo","В этом каталоге нет свойств слова","此目录缺少加成","此目錄缺少加成"}},
    {"No lower rune",{"Keine niedrigere Rune","No hay runa inferior","No hay runa inferior","Aucune rune inférieure","Nessuna runa inferiore","下位ルーンなし","하위 룬 없음","Brak niższej runy","Nenhuma runa inferior","Нет младшей руны","没有更低级的符文","沒有更低級的符文"}},
    {"Blocked",{"Blockiert","Bloqueada","Bloqueada","Bloquée","Bloccata","不可","불가","Zablokowane","Bloqueada","Невозможно","受阻","受阻"}},
    {"Upgrade chain needs {0} more",{"Aufwertung braucht noch {0}","Faltan {0} para mejorar","Faltan {0} para mejorar","Il faut encore {0} pour améliorer","Servono altri {0} per migliorare","強化にあと {0} 必要","업그레이드에 {0} 더 필요","Do ulepszenia brakuje: {0}","Faltam {0} para melhorar","Для улучшения нужно ещё {0}","升级还需要 {0}","升級還需要 {0}"}},
    {"All runes owned. No upgrades needed.",{"Alle Runen vorhanden. Keine Aufwertung nötig.","Tienes todas las runas. No hace falta mejorar.","Tienes todas las runas. No hace falta mejorar.","Toutes les runes possédées. Aucune amélioration requise.","Hai tutte le rune. Nessun miglioramento necessario.","全ルーン所持。強化不要。","모든 룬 보유. 업그레이드 필요 없음.","Masz wszystkie runy. Ulepszenia zbędne.","Todas as runas na mão. Nenhuma melhoria necessária.","Все руны есть. Улучшения не нужны.","已拥有全部符文。无需升级。","已擁有全部符文。無需升級。"}},
    {"Unknown",{"Unbekannt","Desconocido","Desconocido","Inconnu","Sconosciuto","不明","알 수 없음","Nieznane","Desconhecido","Неизвестно","未知","未知"}},
    {"Ready",{"Bereit","Lista","Lista","Prête","Pronta","作成可能","완성 가능","Gotowe","Pronta","Готово","就绪","就緒"}},
    {"{0} can cube",{"{0} würfelbar","{0} con el cubo","{0} con el cubo","{0} au cube","{0} col cubo","{0} キューブ可","{0}개 큐브 가능","{0} z kostki","{0} no cubo","{0} в кубе","{0} 可合成","{0} 可合成"}},
    {"Missing {0}",{"Fehlt: {0}","Falta {0}","Falta {0}","Manque {0}","Manca {0}","不足: {0}","부족: {0}","Brak: {0}","Falta {0}","Нет: {0}","缺少 {0}","缺少 {0}"}},
    {"{0} missing",{"{0} fehlen","Faltan {0}","Faltan {0}","{0} manquantes","Ne mancano {0}","{0} 不足","{0}개 부족","Brak: {0}","Faltam {0}","Не хватает: {0}","缺少 {0} 个","缺少 {0} 個"}},
    {"Superior",{"Gut","Superior","Superior","De bonne qualité","Superiore","上質","슈페리어","Dobrej jakości","Superior","Превосходное","超强","超強"}},
    {"Normal",{"Normal","Normal","Normal","Normal","Normale","ノーマル","일반","Zwykły","Normal","Обычное","普通","普通"}},
    {"Low quality",{"Schlechte Qualität","Baja calidad","Baja calidad","Mauvaise facture","Bassa qualità","低品質","저품질","Niskiej jakości","Baixa qualidade","Низкое качество","低质量","低品質"}},
    {"L3 closes",{"L3 schließt","L3 cierra","L3 cierra","L3 ferme","L3 chiude","L3で閉じる","L3로 닫기","L3 zamyka","L3 fecha","L3 закрывает","L3 关闭","L3 關閉"}},
    {"Socket potential",{"Sockelmöglichkeiten","Engarces posibles","Engarces posibles","Châsses possibles","Incavi possibili","ソケットの可能性","소켓 가능성","Możliwe gniazda","Engastes possíveis","Возможные гнёзда","可打孔数","可打孔數"}},
    {"ilvl",{"Gegenstandsstufe","nivel obj.","nivel obj.","niv. objet","liv. ogg.","アイテムLv","아이템 레벨","poz. przedm.","nível do item","ур. предмета","物品等级","物品等級"}},
    {"Cube",{"Würfel","Cubo","Cubo","Cube","Cubo","キューブ","큐브","Kostka","Cubo","Куб","方块","方塊"}},
    {"Unavailable for this quality. Only {0} can add sockets directly.",{"Bei dieser Qualität nicht möglich. Nur {0} kann direkt Sockel hinzufügen.","No disponible para esta calidad. Solo {0} puede añadir engarces directamente.","No disponible para esta calidad. Solo {0} puede añadir engarces directamente.","Impossible pour cette qualité. Seul {0} peut ajouter des châsses directement.","Non disponibile per questa qualità. Solo {0} può aggiungere incavi direttamente.","この品質では不可。ソケットを直接追加できるのは{0}だけです。","이 품질에는 불가. 소켓은 {0}만 바로 추가할 수 있습니다.","Niedostępne dla tej jakości. Tylko {0} może bezpośrednio dodać gniazda.","Indisponível para esta qualidade. Só {0} pode adicionar engastes diretamente.","Недоступно для этого качества. Гнёзда напрямую добавляет только {0}.","此品质不可用。只有{0}能直接打孔。","此品質不可用。只有{0}能直接打孔。"}},
    {"Sockets",{"Sockel","Engarces","Engarces","Châsses","Incavi","ソケット","소켓","Gniazda","Engastes","Гнёзда","孔数","孔數"}},
    {"Cap {0}",{"Max. {0}","Máx. {0}","Máx. {0}","Max. {0}","Max {0}","上限 {0}","최대 {0}","Maks. {0}","Máx. {0}","Макс. {0}","上限 {0}","上限 {0}"}},
    {"Catalog unavailable",{"Katalog nicht verfügbar","Catálogo no disponible","Catálogo no disponible","Catalogue indisponible","Catalogo non disponibile","一覧を読み込めません","목록을 불러올 수 없음","Katalog niedostępny","Catálogo indisponível","Каталог недоступен","目录不可用","目錄無法使用"}},
    {"Runewords by socket count",{"Runenwörter nach Sockelzahl","Palabras rúnicas por número de engarces","Palabras rúnicas por número de engarces","Mots runiques par nombre de châsses","Parole runiche per numero di incavi","ソケット数別ルーンワード","소켓 수별 룬어","Słowa runiczne według liczby gniazd","Palavras rúnicas por número de engastes","Рунные слова по числу гнёзд","按孔数列出的符文之语","按孔數列出的符文之語"}},
    {"Runewords at {0} outcomes",{"Runenwörter je nach Ergebnis bei {0}","Palabras rúnicas según el resultado de {0}","Palabras rúnicas según el resultado de {0}","Mots runiques selon le résultat de {0}","Parole runiche per i risultati di {0}","{0}の結果別ルーンワード","{0} 결과별 룬어","Słowa runiczne wg wyniku – {0}","Palavras rúnicas para os resultados de {0}","Рунные слова по результату ({0})","{0}结果对应的符文之语","{0}結果對應的符文之語"}},
    {"No matching runewords",{"Keine passenden Runenwörter","Ninguna palabra rúnica encaja","Ninguna palabra rúnica encaja","Aucun mot runique correspondant","Nessuna parola runica adatta","該当するルーンワードなし","맞는 룬어 없음","Brak pasujących słów runicznych","Nenhuma palavra rúnica compatível","Подходящих рунных слов нет","没有匹配的符文之语","沒有符合的符文之語"}},
    {"Rune counts unavailable",{"Runenbestand nicht verfügbar","Recuento de runas no disponible","Conteo de runas no disponible","Compte des runes indisponible","Conteggio delle rune non disponibile","ルーン数を取得できません","룬 수량을 알 수 없음","Brak stanu run","Contagem de runas indisponível","Нет данных о рунах","无法读取符文数量","無法讀取符文數量"}},
    {"Runeword rolls",{"Runenwort-Werte","Tiradas de la palabra rúnica","Tiradas de la palabra rúnica","Jets du mot runique","Tiri della parola runica","ルーンワードの数値","룬어 수치","Wartości słowa runicznego","Valores da palavra rúnica","Значения рунного слова","符文之语数值","符文之語數值"}},
    {"Variable bonus",{"Variabler Bonus","Bonificación variable","Bonificación variable","Bonus variable","Bonus variabile","変動する効果","변동 효과","Zmienna premia","Bônus variável","Переменное свойство","可变加成","可變加成"}},
    {"Rolled",{"Gewürfelt","Obtenido","Obtenido","Obtenu","Ottenuto","実際の値","실제 값","Wylosowane","Obtido","Выпало","实际值","實際值"}},
    {"Possible range",{"Mögliche Spanne","Rango posible","Rango posible","Plage possible","Intervallo possibile","取り得る範囲","가능 범위","Możliwy zakres","Faixa possível","Возможный диапазон","可能范围","可能範圍"}},
    {"Score",{"Wertung","Puntuación","Puntuación","Score","Punteggio","評価","점수","Ocena","Pontuação","Оценка","评分","評分"}},
    {"N/A",{"k. A.","N/D","N/D","N/D","N/D","不明","없음","b.d.","N/D","н/д","无","無"}},
    {"{0} to {1}",{"{0} bis {1}","{0} a {1}","{0} a {1}","{0} à {1}","da {0} a {1}","{0}～{1}","{0}~{1}","{0} do {1}","{0} a {1}","от {0} до {1}","{0} 至 {1}","{0} 至 {1}"}},
    {"Perfect",{"Perfekt","Perfecto","Perfecto","Parfait","Perfetto","完璧","완벽","Idealne","Perfeito","Идеал","完美","完美"}},
    {"Score within range",{"Wertung innerhalb der Spanne","Puntuación dentro del rango","Puntuación dentro del rango","Score dans la plage","Punteggio nell'intervallo","範囲内の評価","범위 내 점수","Ocena w zakresie","Pontuação na faixa","Оценка в диапазоне","范围内评分","範圍內評分"}},
    {"0% minimum",{"0% Minimum","0% mínimo","0% mínimo","0 % minimum","0% minimo","0% 最低","0% 최저","0% minimum","0% mínimo","0% минимум","0% 最低","0% 最低"}},
    {"100% perfect",{"100% perfekt","100% perfecto","100% perfecto","100 % parfait","100% perfetto","100% 完璧","100% 완벽","100% idealne","100% perfeito","100% идеал","100% 完美","100% 完美"}},
    {"Runeword ranges unavailable",{"Runenwort-Spannen nicht verfügbar","Rangos de la palabra rúnica no disponibles","Rangos de la palabra rúnica no disponibles","Plages du mot runique indisponibles","Intervalli della parola runica non disponibili","数値範囲を取得できません","수치 범위를 알 수 없음","Brak zakresów słowa runicznego","Faixas da palavra rúnica indisponíveis","Диапазоны рунного слова недоступны","无法读取数值范围","無法讀取數值範圍"}},
    {"Fixed bonuses only. No variable rolls.",{"Nur feste Boni. Keine variablen Werte.","Solo bonificaciones fijas. Sin tiradas variables.","Solo bonificaciones fijas. Sin tiradas variables.","Bonus fixes uniquement. Aucun jet variable.","Solo bonus fissi. Nessun tiro variabile.","固定効果のみ。変動値はありません。","고정 효과만 있음. 변동 수치 없음.","Tylko stałe premie. Brak zmiennych wartości.","Apenas bônus fixos. Sem valores variáveis.","Только постоянные свойства. Переменных нет.","仅有固定加成。没有可变数值。","僅有固定加成。沒有可變數值。"}},
    {"Runewords with this rune",{"Runenwörter mit dieser Rune","Palabras rúnicas con esta runa","Palabras rúnicas con esta runa","Mots runiques avec cette rune","Parole runiche con questa runa","このルーンを使うルーンワード","이 룬이 들어가는 룬어","Słowa runiczne z tą runą","Palavras rúnicas com esta runa","Рунные слова с этой руной","使用此符文的符文之语","使用此符文的符文之語"}},
    {"Runewords for this base",{"Runenwörter für diese Basis","Palabras rúnicas para esta base","Palabras rúnicas para esta base","Mots runiques pour cette base","Parole runiche per questa base","このベースのルーンワード","이 기본 아이템의 룬어","Słowa runiczne dla tej bazy","Palavras rúnicas para esta base","Рунные слова для этой основы","适合此底材的符文之语","適合此底材的符文之語"}},
    {"Pick it up to open the guide",{"Aufheben, um den Leitfaden zu öffnen","Recógelo para abrir la guía","Recógelo para abrir la guía","Ramassez-le pour ouvrir le guide","Raccoglilo per aprire la guida","拾うとガイドが開きます","주우면 안내서가 열립니다","Podnieś, aby otworzyć poradnik","Pegue-o para abrir o guia","Поднимите, чтобы открыть справочник","拾取以打开指南","拾取以開啟指南"}},
    {"Click left stick (L3) to open",{"Linken Stick drücken (L3) zum Öffnen","Pulsa el stick izquierdo (L3) para abrir","Presiona el stick izquierdo (L3) para abrir","Cliquez sur le stick gauche (L3) pour ouvrir","Premi la levetta sinistra (L3) per aprire","左スティック押し込み (L3) で開く","왼쪽 스틱 누르기(L3)로 열기","Wciśnij lewą gałkę (L3), aby otworzyć","Pressione o analógico esquerdo (L3) para abrir","Нажмите левый стик (L3), чтобы открыть","按下左摇杆 (L3) 打开","按下左搖桿 (L3) 開啟"}},
    {"{0} of {1} complete",{"{0} von {1} komplett","{0} de {1} completas","{0} de {1} completas","{0} sur {1} complets","{0} di {1} complete","{1} 中 {0} 完成","{1}개 중 {0}개 완성","Gotowe: {0} z {1}","{0} de {1} completas","Готово {0} из {1}","{1} 个中完成 {0} 个","{1} 個中完成 {0} 個"}},
    {"{0} recipes",{"{0} Rezepte","{0} recetas","{0} recetas","{0} recettes","{0} ricette","レシピ {0}","조합법 {0}개","Przepisy: {0}","{0} receitas","Рецептов: {0}","{0} 个配方","{0} 個配方"}},
    {"Trigger on a runeword: its bonuses",{"Abzug auf ein Runenwort: seine Boni","Gatillo en una palabra rúnica: sus bonificaciones","Gatillo en una palabra rúnica: sus bonificaciones","Gâchette sur un mot runique : ses bonus","Grilletto su una parola runica: i suoi bonus","ルーンワードでトリガー: 効果を表示","룬어에서 트리거: 효과 보기","Spust na słowie runicznym: jego premie","Gatilho numa palavra rúnica: seus bônus","Курок на рунном слове: его свойства","在符文之语上扣扳机:查看加成","在符文之語上扣扳機:查看加成"}},
    {"Socket order",{"Sockelreihenfolge","Orden de engarce","Orden de engarce","Ordre des châsses","Ordine degli incavi","装着順","장착 순서","Kolejność w gniazdach","Ordem de engaste","Порядок рун","镶嵌顺序","鑲嵌順序"}},
    {"No runewords fit this base and socket count",{"Kein Runenwort passt zu Basis und Sockelzahl","Ninguna palabra rúnica encaja con esta base y engarces","Ninguna palabra rúnica encaja con esta base y engarces","Aucun mot runique pour cette base et ces châsses","Nessuna parola runica per questa base e questi incavi","このベースとソケット数に合うルーンワードはありません","이 기본 아이템과 소켓 수에 맞는 룬어 없음","Żadne słowo runiczne nie pasuje do tej bazy i gniazd","Nenhuma palavra rúnica serve para esta base e engastes","Нет рунных слов для этой основы и числа гнёзд","没有适合此底材和孔数的符文之语","沒有適合此底材和孔數的符文之語"}},
    {"No recipes use this rune",{"Kein Rezept nutzt diese Rune","Ninguna receta usa esta runa","Ninguna receta usa esta runa","Aucune recette n'utilise cette rune","Nessuna ricetta usa questa runa","このルーンを使うレシピはありません","이 룬을 쓰는 조합법 없음","Żaden przepis nie używa tej runy","Nenhuma receita usa esta runa","Ни один рецепт не использует эту руну","没有使用此符文的配方","沒有使用此符文的配方"}},
    {"Ladder only",{"Nur Ladder","Solo Ladder","Solo Ladder","Ladder uniquement","Solo Ladder","ラダー限定","래더 전용","Tylko Ladder","Somente Ladder","Только ладдер","仅限天梯","僅限天梯"}},
    {"No longer made on ladder",{"Auf Ladder nicht mehr herstellbar","Ya no se crea en Ladder","Ya no se crea en Ladder","Plus réalisable en Ladder","Non più creabile in Ladder","ラダーでは作成不可に","래더에서 더 이상 제작 불가","Na Ladderze już niedostępne","Não é mais criada no Ladder","Больше не создаётся в ладдере","天梯中已无法制作","天梯中已無法製作"}},
    {"Ladder season {0}",{"Ladder-Saison {0}","Temporada Ladder {0}","Temporada Ladder {0}","Saison Ladder {0}","Stagione Ladder {0}","ラダーシーズン {0}","래더 시즌 {0}","Sezon Ladder {0}","Temporada Ladder {0}","Сезон ладдера {0}","天梯赛季 {0}","天梯賽季 {0}"}},
    {"Ladder seasons {0}",{"Ladder-Saisons {0}","Temporadas Ladder {0}","Temporadas Ladder {0}","Saisons Ladder {0}","Stagioni Ladder {0}","ラダーシーズン {0}","래더 시즌 {0}","Sezony Ladder {0}","Temporadas Ladder {0}","Сезоны ладдера {0}","天梯赛季 {0}","天梯賽季 {0}"}},
    {"no longer made on ladder",{"auf Ladder nicht mehr herstellbar","ya no se crea en Ladder","ya no se crea en Ladder","plus réalisable en Ladder","non più creabile in Ladder","ラダーでは作成不可に","래더에서 더 이상 제작 불가","na Ladderze już niedostępne","não é mais criada no Ladder","больше не создаётся в ладдере","天梯中已无法制作","天梯中已無法製作"}},
    {"ladder only",{"nur Ladder","solo Ladder","solo Ladder","Ladder uniquement","solo Ladder","ラダー限定","래더 전용","tylko Ladder","somente Ladder","только ладдер","仅限天梯","僅限天梯"}},
    {"All weapons",{"Alle Waffen","Todas las armas","Todas las armas","Toutes les armes","Tutte le armi","全武器","모든 무기","Wszystkie bronie","Todas as armas","Всё оружие","所有武器","所有武器"}},
    {"Melee",{"Nahkampf","Cuerpo a cuerpo","Cuerpo a cuerpo","Corps à corps","Mischia","近接","근접","Walka wręcz","Corpo a corpo","Ближний бой","近战","近戰"}},
    {"Missile",{"Fernkampf","A distancia","A distancia","À distance","A distanza","遠隔","원거리","Dystansowe","À distância","Дальний бой","远程","遠程"}},
    {"Body armor",{"Rüstungen","Armaduras","Armaduras","Armures","Armature","鎧","갑옷","Zbroje","Armaduras","Доспехи","盔甲","盔甲"}},
    {"Weapons",{"Waffen","Armas","Armas","Armes","Armi","武器","무기","Bronie","Armas","Оружие","武器","武器"}},
    {"Melee Weapons",{"Nahkampfwaffen","Armas cuerpo a cuerpo","Armas cuerpo a cuerpo","Armes de corps à corps","Armi da mischia","近接武器","근접 무기","Broń do walki wręcz","Armas corpo a corpo","Оружие ближнего боя","近战武器","近戰武器"}},
    {"Missile Weapons",{"Fernkampfwaffen","Armas a distancia","Armas a distancia","Armes à distance","Armi a distanza","遠隔武器","원거리 무기","Broń dystansowa","Armas à distância","Оружие дальнего боя","远程武器","遠程武器"}},
    {"Swords",{"Schwerter","Espadas","Espadas","Épées","Spade","剣","검","Miecze","Espadas","Мечи","剑","劍"}},
    {"Axes",{"Äxte","Hachas","Hachas","Haches","Asce","斧","도끼","Topory","Machados","Топоры","斧","斧"}},
    {"Maces",{"Streitkolben","Mazas","Mazas","Masses","Mazze","メイス","철퇴","Buzdygany","Maças","Булавы","锤","錘"}},
    {"Clubs",{"Keulen","Garrotes","Garrotes","Gourdins","Clave","棍棒","곤봉","Pałki","Clavas","Дубины","棒","棒"}},
    {"Hammers",{"Hämmer","Martillos","Martillos","Marteaux","Martelli","ハンマー","망치","Młoty","Martelos","Молоты","战锤","戰鎚"}},
    {"Scepters",{"Zepter","Cetros","Cetros","Sceptres","Scettri","セプター","홀","Berła","Cetros","Скипетры","权杖","權杖"}},
    {"Polearms",{"Stangenwaffen","Armas de asta","Armas de asta","Armes d'hast","Armi in asta","長柄武器","장창","Broń drzewcowa","Armas de haste","Древковое оружие","长柄武器","長柄武器"}},
    {"Spears",{"Speere","Lanzas","Lanzas","Lances","Lance","槍","창","Włócznie","Lanças","Копья","长矛","長矛"}},
    {"Staves",{"Kampfstäbe","Bastones","Bastones","Bâtons","Bastoni","杖","지팡이","Kostury","Cajados","Посохи","法杖","法杖"}},
    {"Daggers",{"Dolche","Dagas","Dagas","Dagues","Pugnali","ダガー","단검","Sztylety","Adagas","Кинжалы","匕首","匕首"}},
    {"Claws",{"Klauen","Garras","Garras","Griffes","Artigli","鉤爪","클로","Szpony","Garras","Когти","爪","爪"}},
    {"Wands",{"Zauberstäbe","Varas","Varitas","Baguettes","Bacchette","ワンド","마법봉","Różdżki","Varinhas","Жезлы","魔杖","魔杖"}},
    {"Orbs",{"Kugeln","Orbes","Orbes","Orbes","Sfere","オーブ","보주","Kule","Orbes","Сферы","法珠","法珠"}},
    {"Bows",{"Bögen","Arcos","Arcos","Arcs","Archi","弓","활","Łuki","Arcos","Луки","弓","弓"}},
    {"Crossbows",{"Armbrüste","Ballestas","Ballestas","Arbalètes","Balestre","クロスボウ","석궁","Kusze","Bestas","Арбалеты","弩","弩"}},
    {"Body Armor",{"Rüstungen","Armaduras","Armaduras","Armures","Armature","鎧","갑옷","Zbroje","Armaduras","Доспехи","盔甲","盔甲"}},
    {"Helms",{"Helme","Yelmos","Cascos","Heaumes","Elmi","兜","투구","Hełmy","Elmos","Шлемы","头盔","頭盔"}},
    {"Circlets",{"Diademe","Diademas","Diademas","Diadèmes","Diademi","サークレット","서클릿","Diademy","Diademas","Венцы","头环","頭環"}},
    {"Druid Pelts",{"Druidenpelze","Pieles de druida","Pieles de druida","Peaux de druide","Pelli da druido","ドルイドの毛皮","드루이드 가죽","Skóry druida","Peles de druida","Шкуры друида","德鲁伊头饰","德魯伊頭飾"}},
    {"Barbarian Helms",{"Barbarenhelme","Yelmos de bárbaro","Cascos de bárbaro","Heaumes de barbare","Elmi da barbaro","バーバリアンの兜","바바리안 투구","Hełmy barbarzyńcy","Elmos de bárbaro","Шлемы варвара","野蛮人头盔","野蠻人頭盔"}},
    {"Shields",{"Schilde","Escudos","Escudos","Boucliers","Scudi","盾","방패","Tarcze","Escudos","Щиты","盾牌","盾牌"}},
    {"Paladin Shields",{"Paladinschilde","Escudos de paladín","Escudos de paladín","Boucliers de paladin","Scudi da paladino","パラディンの盾","성기사 방패","Tarcze paladyna","Escudos de paladino","Щиты паладина","圣骑士盾牌","聖騎士盾牌"}},
    {"Necromancer Heads",{"Totenbeschwörer-Köpfe","Cabezas de nigromante","Cabezas de nigromante","Têtes de nécromancien","Teste da negromante","ネクロマンサーの頭部","강령술사 머리","Głowy nekromanty","Cabeças de necromante","Головы некроманта","死灵法师头颅","死靈法師頭顱"}},
    {"Grimoires",{"Grimoires","Grimorios","Grimorios","Grimoires","Grimori","魔導書","마법서","Grymuary","Grimórios","Гримуары","魔典","魔典"}},
};
// A label in the current language; the English itself when it has no row.
inline const char* Tr(std::string_view english) {
    const int l = Current();
    for (const auto& p : Phrases)
        if (english == p.en) return l == enUS ? p.en : p.t[l - 1];
    return english.data();
}
// A label with {0}, {1} ... filled in.
inline std::string Fmt(std::string_view pattern, std::initializer_list<std::string> args) {
    std::string out;
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '{' && i + 2 < pattern.size() && pattern[i + 2] == '}' && pattern[i + 1] >= '0' && pattern[i + 1] <= '9') {
            const size_t n = size_t(pattern[i + 1] - '0');
            if (n < args.size()) out += *(args.begin() + n);
            i += 2;
            continue;
        }
        out += pattern[i];
    }
    return out;
}
inline std::string Tr(std::string_view pattern, std::initializer_list<std::string> args) { return Fmt(Tr(pattern), args); }

// A rune's name (1 El ... 33 Zod) in the game's language.
inline std::string Rune(int n) {
    constexpr const char* names[] = {"El", "Eld", "Tir", "Nef", "Eth", "Ith", "Tal", "Ral", "Ort", "Thul", "Amn",
                                     "Sol", "Shael", "Dol", "Hel", "Io", "Lum", "Ko", "Fal", "Lem", "Pul", "Um",
                                     "Mal", "Ist", "Gul", "Vex", "Ohm", "Lo", "Sur", "Ber", "Jah", "Cham", "Zod"};
    if (n < 1 || n > 33) return {};
    return Game("rune " + std::to_string(n), names[n - 1]);
}
// Rune codes ("r08 r09 r07") as the runes' names, space separated.
inline std::string Runes(std::string_view codes) {
    std::string out;
    size_t at = 0;
    while (at < codes.size()) {
        size_t end = codes.find(' ', at);
        if (end == std::string_view::npos) end = codes.size();
        const auto word = codes.substr(at, end - at);
        if (word.size() == 3 && word[0] == 'r' && word[1] >= '0' && word[1] <= '9' && word[2] >= '0' && word[2] <= '9') {
            const auto name = Rune((word[1] - '0') * 10 + (word[2] - '0'));
            if (!name.empty()) out += (out.empty() ? "" : " ") + name;
        }
        at = end + 1;
    }
    return out;
}
// A gem by grade (0 chipped, 1 flawed, 2 normal, 3 flawless, 4 perfect) and stone (0 topaz, 1 amethyst,
// 2 sapphire, 3 ruby, 4 emerald, 5 diamond), as the game names it.
inline std::string Gem(int grade, int stone) {
    constexpr const char* grades[] = {"Chipped ", "Flawed ", "", "Flawless ", "Perfect "};
    constexpr const char* stones[] = {"Topaz", "Amethyst", "Sapphire", "Ruby", "Emerald", "Diamond"};
    constexpr char gradeCode[] = {'c', 'f', 's', 'l', 'p'};
    constexpr char stoneCode[] = {'y', 'v', 'b', 'r', 'g', 'w'};
    if (grade < 0 || grade > 4 || stone < 0 || stone > 5) return {};
    std::string code{'g', gradeCode[grade], stoneCode[stone]};
    if (grade == 3 && stone == 1) code = "gzv";   // the game's flawless amethyst is gzv, not glv
    return Game("gem " + code, std::string(grades[grade]) + stones[stone]);
}
// A runeword's name, by its Runes row (a split card's id less 1000).
inline std::string Word(uint32_t record, const std::string& english) {
    return Game("word " + std::to_string(record % 1000), english);
}
// Its bonus lines in the game's language; empty when the file has none (the caller keeps the catalog's).
inline std::vector<std::string> Stats(uint32_t record) {
    std::vector<std::string> lines;
    const auto* text = Game("stats " + std::to_string(record % 1000));
    if (!text) return lines;
    size_t at = 0;
    while (at <= text->size()) {
        const size_t end = std::min(text->find('|', at), text->size());
        if (end > at) lines.emplace_back(text->substr(at, end - at));
        at = end + 1;
    }
    return lines;
}
// A rune's socket bonus in a weapon ('w'), a helm or body armor ('h') or a shield ('s'); empty without one.
inline std::string Bonus(int n, char slot) {
    const auto* text = Game("bonus " + std::to_string(n) + " " + slot);
    return text ? *text : std::string{};
}
// A rolled bonus's wording ('#' where the value goes), by its property and parameter; the fallback without one.
inline std::string RollLabel(const std::string& code, const std::string& param, const std::string& fallback) {
    return Game("roll " + code + " " + param, fallback);
}
// Item type codes ("swor axe") as words ("Swords, Axes") in the current language.
inline std::string Types(std::string_view codes) {
    struct Pair { const char* code; const char* name; };
    constexpr Pair pairs[] = {
        {"weap", "Weapons"}, {"mele", "Melee Weapons"}, {"miss", "Missile Weapons"}, {"swor", "Swords"},
        {"axe", "Axes"}, {"mace", "Maces"}, {"club", "Clubs"}, {"hamm", "Hammers"}, {"scep", "Scepters"},
        {"pole", "Polearms"}, {"spea", "Spears"}, {"staf", "Staves"}, {"knif", "Daggers"}, {"h2h", "Claws"},
        {"wand", "Wands"}, {"orb", "Orbs"}, {"bow", "Bows"}, {"xbow", "Crossbows"}, {"tors", "Body Armor"},
        {"helm", "Helms"}, {"circ", "Circlets"}, {"pelt", "Druid Pelts"}, {"phlm", "Barbarian Helms"},
        {"shld", "Shields"}, {"ashd", "Paladin Shields"}, {"pala", "Paladin Shields"}, {"head", "Necromancer Heads"},
        {"grim", "Grimoires"},
    };
    std::string out;
    std::vector<std::string> seen;
    size_t at = 0;
    while (at < codes.size()) {
        size_t end = codes.find(' ', at);
        if (end == std::string_view::npos) end = codes.size();
        const auto word = codes.substr(at, end - at);
        std::string name(word);
        for (const Pair& pair : pairs)
            if (word == pair.code) name = Tr(pair.name);
        bool repeat = false;
        for (const auto& s : seen) repeat = repeat || s == name;
        if (!word.empty() && !repeat) {
            out += (out.empty() ? "" : ", ") + name;
            seen.push_back(name);
        }
        at = end + 1;
    }
    return out;
}
// The blacksmith's name as the game writes it.
inline std::string Larzuk() { return Game("ui Larzuk", "Larzuk"); }
}   // namespace framevr::runeguide::lang
