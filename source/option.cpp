#include "option.h"
#include "draw.h"
#include "ui.h"
#include "select.h"
#include <jansson.h>

Options g_opt;
static Options g_saved;			// 最後に保存した内容(変更があった時だけ書き込む)
static bool g_saved_valid = false;
static int g_page = 1;
#define MAX_OPTION_PAGE 5

const u32 KEYMAP_MASK[KEYMAP_NUM] = {
	KEY_A, KEY_B, KEY_X, KEY_Y, KEY_R, KEY_ZR, KEY_L, KEY_ZL,
	KEY_DUP, KEY_DDOWN, KEY_DRIGHT, KEY_DLEFT,
	KEY_CPAD_UP, KEY_CPAD_DOWN, KEY_CPAD_RIGHT, KEY_CPAD_LEFT,
	KEY_CSTICK_UP, KEY_CSTICK_DOWN, KEY_CSTICK_RIGHT, KEY_CSTICK_LEFT,
};

static const char* KEYMAP_JSON[KEYMAP_NUM] = {
	"KEY_A", "KEY_B", "KEY_X", "KEY_Y", "KEY_R", "KEY_ZR", "KEY_L", "KEY_ZL",
	"KEY_DUP", "KEY_DDOWN", "KEY_DRIGHT", "KEY_DLEFT",
	"KEY_CPAD_UP", "KEY_CPAD_DOWN", "KEY_CPAD_RIGHT", "KEY_CPAD_LEFT",
	"KEY_CSTICK_UP", "KEY_CSTICK_DOWN", "KEY_CSTICK_RIGHT", "KEY_CSTICK_LEFT",
};

static const int KEYMAP_DEFAULT[KEYMAP_NUM] = {
	KEYMAP_KATSU, KEYMAP_DON, KEYMAP_KATSU, KEYMAP_DON, KEYMAP_KATSU, KEYMAP_KATSU, KEYMAP_KATSU, KEYMAP_KATSU,
	KEYMAP_KATSU, KEYMAP_DON, KEYMAP_DON, KEYMAP_KATSU,
	KEYMAP_KATSU, KEYMAP_DON, KEYMAP_DON, KEYMAP_KATSU,
	KEYMAP_KATSU, KEYMAP_DON, KEYMAP_KATSU, KEYMAP_DON,
};

static const char* TEXT_TABLE[LANG_NUM][TEXT_NUM] = {
	{	// JP
		"ON", "OFF", "かんたん", "ふつう", "むずかしい", "おに", "オート", "はやさ", "x1", "x2", "x3", "x4", "ステルス", "あべこべ", "ランダム", "25%", "50%", "言語", "日本語",
		"English", "Español", "バッファサイズ", "リセット", "fps表示", "ボタン割り当て", "スコア", "最大コンボ数", "良", "可", "不可", "連打数", "STARTボタンを押して戻る", "演奏を続ける",
		"はじめからやり直す", "曲選択に戻る", "3ds/dspfirm.cdc がないため\n音が流れません。\nDSP1 を起動してください。", "音楽ファイルが見つかりません",
		"対応していない形式の音楽ファイルです\n(ogg/mp3/wav/aiff/flac に対応)", "おに(裏)", "Now Loading...", "曲が見つかりません\n\nSDカードの tjafiles フォルダに\nTJAファイルと音源を入れてください",
		"譜面を読み込めませんでした", "曲", "START: 終了", "決定", "戻る", "5曲移動", "終了", "基本", "詳細", "判定", "キー", "ポーズ", "判定の幅(秒)", "ボタンをタッチしてドン/カツ/なしを切り替え", "検索",
		"曲名・サブタイトルの一部を入力", "見つかりませんでした", "検索を解除", "選曲中の曲再生", "表示", "曲名", "進み具合バー", "判定数", "演奏画面に表示するもの", "ノーツの文字", "閉じる", "段位道場", "合格", "金合格",
		"不合格", "魂ゲージ", "良の数", "可の数", "不可の数", "スコア", "連打数", "叩けた数", "最大コンボ", "タワー", "曲", "譜面", "精度", "アドリブ", "爆弾", "譜面に WAVE が書かれていません",
		"曲リストを確認中…", "曲リストを更新中…", "曲リストを更新しました", "フルコンボ!", "十字キー / タッチで向きを変える  カツを食べよう", "A / タッチ: もう一度", "B: 選曲画面に戻る", "段位", "%d曲目 / %d",
		"ノーツの口パク", "配点", "通常", "真打",
	},
	{	// EN
		"ON", "OFF", "Easy", "Normal", "Hard", "Extreme", "Auto", "Speed", "x1", "x2", "x3", "x4", "Vanish", "Inverse", "Random", "25%", "50%",
		"Language", "日本語", "English", "Español", "Buffer size", "Reset", "Show FPS", "Button mapping", "Score", "Max combo", "GOOD", "OK", "BAD",
		"Drumroll", "Press START to return", "Continue", "Retry", "Back to song select",
		"No sound because\n3ds/dspfirm.cdc is missing.\nPlease run DSP1.", "Sound file not found",
		"Unsupported sound file format\n(ogg/mp3/wav/aiff/flac are supported)", "Extreme (Ura)", "Now Loading...",
		"No songs found.\n\nPut TJA files and sound files in\nthe tjafiles folder on the SD card.", "Failed to load the chart", "songs",
		"START: Exit", "OK", "Back", "Skip 5", "Exit", "Basic", "Detail", "Judge", "Keys", "Paused", "Timing window (sec)",
		"Tap a button to cycle Don / Ka / None", "Search", "Part of the title or subtitle", "No matching songs", "Clear search", "Song preview",
		"Display", "Song title", "Progress bar", "Judge count", "Shown on the play screen", "Note text", "Close", "Dan-i Dojo", "PASS",
		"GOLD PASS", "FAILED", "Soul gauge", "GOODs", "OKs", "BADs", "Score", "Drumroll hits", "Hits", "Max combo", "Tower", "Song", "Chart",
		"Accuracy", "ADLIB", "Bombs", "The chart has no WAVE", "Checking songs...", "Updating song list...", "Song list updated", "FULL COMBO!",
		"D-Pad / touch to turn  Eat the Ka notes!", "A / touch: play again", "B: back to song select", "Dan", "Song %d / %d", "Note animation", "Scoring", "Normal", "Shin-uchi",
	},
	{	// ES
		"ON", "OFF", "Fácil", "Normal", "Difícil", "Extremo", "Auto", "Velocidad", "x1", "x2", "x3", "x4", "Invisible", "Inversa", "Aleatorio",
		"25%", "50%", "Idioma", "日本語", "English", "Español", "Tamaño del búfer", "Restablecer", "Mostrar FPS", "Asignación de botones",
		"Puntuación", "Combo máximo", "BIEN", "OK", "MAL", "Redoble", "Pulsa START para volver", "Continuar", "Reintentar",
		"Volver a la selección", "No hay sonido porque\nfalta 3ds/dspfirm.cdc.\nEjecuta DSP1.", "No se encontró el archivo de sonido",
		"Formato de sonido no compatible\n(compatibles: ogg/mp3/wav/aiff/flac)", "Extremo (Ura)", "Cargando...",
		"No se encontraron canciones.\n\nPon los archivos TJA y de sonido\nen la carpeta tjafiles de la tarjeta SD.",
		"No se pudo cargar la partitura", "canciones", "START: Salir", "Aceptar", "Atrás", "Saltar 5", "Salir", "Básico", "Detalle", "Precisión",
		"Botones", "Pausa", "Margen de tiempo (s)", "Toca un botón para cambiar Don / Ka / Nada", "Buscar", "Parte del título o subtítulo",
		"No hay resultados", "Borrar búsqueda", "Vista previa", "Pantalla", "Título", "Barra de progreso", "Recuento",
		"Lo que se muestra al jugar", "Texto de notas", "Cerrar", "Dan-i Dojo", "APROBADO", "APROBADO ORO", "NO APROBADO", "Medidor de alma",
		"BIENes", "OKs", "MALes", "Puntuación", "Golpes de redoble", "Golpes", "Combo máximo", "Torre", "Canción", "Partitura", "Precisión",
		"ADLIB", "Bombas", "La partitura no tiene WAVE", "Comprobando canciones...", "Actualizando la lista...",
		"Lista de canciones actualizada", "¡COMBO COMPLETO!", "Cruceta / toque para girar  ¡Come las notas Ka!", "A / toque: otra vez",
		"B: volver a la selección", "Dan", "Canción %d / %d", "Animación de notas", "Puntuación", "Normal", "Shin-uchi",
	},
	{	// FR
		"ON", "OFF", "Facile", "Normal", "Difficile", "Extrême", "Auto", "Vitesse", "x1", "x2", "x3", "x4", "Invisible", "Inversé", "Aléatoire",
		"25%", "50%", "Langue", "日本語", "English", "Español", "Taille du tampon", "Réinitialiser", "Afficher les FPS", "Attribution des boutons",
		"Score", "Combo max", "BON", "OK", "MAUVAIS", "Roulement", "Appuyez sur START", "Continuer", "Recommencer", "Retour à la sélection",
		"Pas de son car\n3ds/dspfirm.cdc est absent.\nLancez DSP1.", "Fichier audio introuvable",
		"Format audio non pris en charge\n(ogg/mp3/wav/aiff/flac acceptés)", "Extrême (Ura)", "Chargement...",
		"Aucune chanson trouvée.\n\nPlacez les fichiers TJA et audio\ndans le dossier tjafiles de la carte SD.",
		"Impossible de charger la partition", "chansons", "START : Quitter", "OK", "Retour", "Sauter 5", "Quitter", "Base", "Détails", "Timing",
		"Boutons", "Pause", "Fenêtre de timing (s)", "Touchez un bouton : Don / Ka / Aucun", "Rechercher", "Partie du titre ou du sous-titre",
		"Aucun résultat", "Effacer la recherche", "Aperçu musical", "Affichage", "Titre", "Barre de progression", "Jugements",
		"Affiché pendant la partie", "Texte des notes", "Fermer", "Dan-i Dojo", "RÉUSSI", "RÉUSSI OR", "ÉCHEC", "Jauge d'âme", "BON", "OK",
		"MAUVAIS", "Score", "Coups de roulement", "Coups", "Combo max", "Tour", "Chanson", "Partition", "Précision", "ADLIB", "Bombes",
		"La partition n'a pas de WAVE", "Vérification...", "Mise à jour de la liste...", "Liste des chansons mise à jour", "FULL COMBO !",
		"Croix / toucher pour tourner  Mangez les notes Ka !", "A / toucher : rejouer", "B : retour à la sélection", "Dan", "Chanson %d / %d",
		"Animation des notes", "Score", "Normal", "Shin-uchi",
	},
	{	// DE
		"ON", "OFF", "Einfach", "Normal", "Schwer", "Extrem", "Auto", "Tempo", "x1", "x2", "x3", "x4", "Unsichtbar", "Umgekehrt", "Zufall",
		"25%", "50%", "Sprache", "日本語", "English", "Español", "Puffergröße", "Zurücksetzen", "FPS anzeigen", "Tastenbelegung", "Punkte",
		"Max. Combo", "GUT", "OK", "SCHLECHT", "Trommelwirbel", "START zum Zurückkehren", "Weiterspielen", "Neu starten", "Zur Songauswahl",
		"Kein Ton, da\n3ds/dspfirm.cdc fehlt.\nBitte DSP1 ausführen.", "Audiodatei nicht gefunden",
		"Nicht unterstütztes Audioformat\n(ogg/mp3/wav/aiff/flac werden unterstützt)", "Extrem (Ura)", "Lädt...",
		"Keine Songs gefunden.\n\nLege TJA- und Audiodateien in den\nOrdner tjafiles auf der SD-Karte.",
		"Notenblatt konnte nicht geladen werden", "Songs", "START: Beenden", "OK", "Zurück", "5 springen", "Beenden", "Basis", "Details",
		"Timing", "Tasten", "Pause", "Timing-Fenster (s)", "Taste antippen: Don / Ka / Keine", "Suchen", "Teil von Titel oder Untertitel",
		"Keine Treffer", "Suche löschen", "Songvorschau", "Anzeige", "Songtitel", "Fortschrittsbalken", "Bewertungen", "Im Spiel angezeigt",
		"Notentext", "Schließen", "Dan-i Dojo", "BESTANDEN", "GOLD BESTANDEN", "NICHT BESTANDEN", "Seelenleiste", "GUTs", "OKs", "SCHLECHTs",
		"Punkte", "Wirbel-Schläge", "Treffer", "Max. Combo", "Turm", "Song", "Notenblatt", "Genauigkeit", "ADLIB", "Bomben",
		"Das Notenblatt hat kein WAVE", "Songs werden geprüft...", "Songliste wird aktualisiert...", "Songliste aktualisiert", "FULL COMBO!",
		"Steuerkreuz / Tippen zum Drehen  Friss die Ka-Noten!", "A / Tippen: nochmal", "B: zur Songauswahl", "Dan", "Song %d / %d",
		"Notenanimation", "Punktesystem", "Normal", "Shin-uchi",
	},
	{	// IT
		"ON", "OFF", "Facile", "Normale", "Difficile", "Estremo", "Auto", "Velocità", "x1", "x2", "x3", "x4", "Invisibile", "Invertito",
		"Casuale", "25%", "50%", "Lingua", "日本語", "English", "Español", "Dimensione buffer", "Ripristina", "Mostra FPS", "Assegnazione tasti",
		"Punteggio", "Combo max", "BUONO", "OK", "MALE", "Rullata", "Premi START per tornare", "Continua", "Ricomincia", "Torna alla selezione",
		"Nessun suono perché\nmanca 3ds/dspfirm.cdc.\nAvvia DSP1.", "File audio non trovato",
		"Formato audio non supportato\n(supportati: ogg/mp3/wav/aiff/flac)", "Estremo (Ura)", "Caricamento...",
		"Nessuna canzone trovata.\n\nMetti i file TJA e audio nella\ncartella tjafiles della scheda SD.", "Impossibile caricare lo spartito",
		"canzoni", "START: Esci", "OK", "Indietro", "Salta 5", "Esci", "Base", "Dettagli", "Timing", "Tasti", "Pausa", "Finestra di timing (s)",
		"Tocca un tasto: Don / Ka / Nessuno", "Cerca", "Parte del titolo o sottotitolo", "Nessun risultato", "Cancella ricerca",
		"Anteprima brano", "Schermo", "Titolo", "Barra di avanzamento", "Giudizi", "Mostrato durante il gioco", "Testo note", "Chiudi",
		"Dan-i Dojo", "SUPERATO", "SUPERATO ORO", "NON SUPERATO", "Barra dell'anima", "BUONI", "OK", "MALI", "Punteggio", "Colpi di rullata",
		"Colpi", "Combo max", "Torre", "Canzone", "Spartito", "Precisione", "ADLIB", "Bombe", "Lo spartito non ha WAVE", "Controllo canzoni...",
		"Aggiornamento elenco...", "Elenco canzoni aggiornato", "FULL COMBO!", "Croce / tocco per girare  Mangia le note Ka!",
		"A / tocco: rigioca", "B: torna alla selezione", "Dan", "Canzone %d / %d", "Animazione note", "Punteggio", "Normale", "Shin-uchi",
	},
	{	// PT
		"ON", "OFF", "Fácil", "Normal", "Difícil", "Extremo", "Auto", "Velocidade", "x1", "x2", "x3", "x4", "Invisível", "Invertido",
		"Aleatório", "25%", "50%", "Idioma", "日本語", "English", "Español", "Tamanho do buffer", "Redefinir", "Mostrar FPS",
		"Mapeamento de botões", "Pontuação", "Combo máximo", "BOM", "OK", "RUIM", "Rufar", "Pressione START para voltar", "Continuar",
		"Recomeçar", "Voltar à seleção", "Sem som porque\nfalta 3ds/dspfirm.cdc.\nExecute o DSP1.", "Arquivo de som não encontrado",
		"Formato de som não suportado\n(suportados: ogg/mp3/wav/aiff/flac)", "Extremo (Ura)", "Carregando...",
		"Nenhuma música encontrada.\n\nColoque os arquivos TJA e de som\nna pasta tjafiles do cartão SD.",
		"Não foi possível carregar a partitura", "músicas", "START: Sair", "OK", "Voltar", "Pular 5", "Sair", "Básico", "Detalhes", "Precisão",
		"Botões", "Pausa", "Janela de tempo (s)", "Toque num botão: Don / Ka / Nenhum", "Buscar", "Parte do título ou subtítulo",
		"Nenhum resultado", "Limpar busca", "Prévia da música", "Exibição", "Título", "Barra de progresso", "Avaliações",
		"Exibido durante o jogo", "Texto das notas", "Fechar", "Dan-i Dojo", "APROVADO", "APROVADO OURO", "REPROVADO", "Medidor de alma", "BONS",
		"OKs", "RUINS", "Pontuação", "Batidas do rufar", "Acertos", "Combo máximo", "Torre", "Música", "Partitura", "Precisão", "ADLIB",
		"Bombas", "A partitura não tem WAVE", "Verificando músicas...", "Atualizando a lista...", "Lista de músicas atualizada", "FULL COMBO!",
		"Direcional / toque para virar  Coma as notas Ka!", "A / toque: jogar de novo", "B: voltar à seleção", "Dan", "Música %d / %d",
		"Animação das notas", "Pontuação", "Normal", "Shin-uchi",
	},
	{	// NL
		"ON", "OFF", "Makkelijk", "Normaal", "Moeilijk", "Extreem", "Auto", "Snelheid", "x1", "x2", "x3", "x4", "Onzichtbaar", "Omgekeerd",
		"Willekeurig", "25%", "50%", "Taal", "日本語", "English", "Español", "Buffergrootte", "Herstellen", "FPS tonen", "Knoptoewijzing", "Score",
		"Max. combo", "GOED", "OK", "SLECHT", "Roffel", "Druk op START", "Doorgaan", "Opnieuw", "Terug naar nummerkeuze",
		"Geen geluid omdat\n3ds/dspfirm.cdc ontbreekt.\nStart DSP1.", "Geluidsbestand niet gevonden",
		"Geluidsformaat niet ondersteund\n(ondersteund: ogg/mp3/wav/aiff/flac)", "Extreem (Ura)", "Laden...",
		"Geen nummers gevonden.\n\nZet TJA- en geluidsbestanden in de\nmap tjafiles op de SD-kaart.", "Partituur kon niet worden geladen",
		"nummers", "START: Afsluiten", "OK", "Terug", "5 verder", "Afsluiten", "Basis", "Details", "Timing", "Knoppen", "Pauze",
		"Timingvenster (s)", "Tik op een knop: Don / Ka / Geen", "Zoeken", "Deel van titel of ondertitel", "Geen resultaten",
		"Zoekopdracht wissen", "Voorbeeld", "Weergave", "Titel", "Voortgangsbalk", "Beoordelingen", "Getoond tijdens het spelen", "Nootteksten",
		"Sluiten", "Dan-i Dojo", "GESLAAGD", "GOUD GESLAAGD", "GEZAKT", "Zielmeter", "GOEDs", "OKs", "SLECHTs", "Score", "Roffelslagen",
		"Treffers", "Max. combo", "Toren", "Nummer", "Partituur", "Nauwkeurigheid", "ADLIB", "Bommen", "De partituur heeft geen WAVE",
		"Nummers controleren...", "Lijst bijwerken...", "Nummerlijst bijgewerkt", "FULL COMBO!",
		"Kruistoets / tik om te draaien  Eet de Ka-noten!", "A / tik: opnieuw", "B: terug naar nummerkeuze", "Dan", "Nummer %d / %d",
		"Notenanimatie", "Score", "Normaal", "Shin-uchi",
	},
	{	// RU
		"ON", "OFF", "Легко", "Нормально", "Сложно", "Экстрим", "Авто", "Скорость", "x1", "x2", "x3", "x4", "Невидимые", "Наоборот", "Случайно",
		"25%", "50%", "Язык", "日本語", "English", "Español", "Размер буфера", "Сброс", "Показ FPS", "Назначение кнопок", "Очки", "Макс. комбо",
		"ХОРОШО", "НОРМ", "ПЛОХО", "Дробь", "Нажмите START", "Продолжить", "Заново", "К выбору песни",
		"Нет звука, так как\nотсутствует 3ds/dspfirm.cdc.\nЗапустите DSP1.", "Аудиофайл не найден",
		"Формат аудио не поддерживается\n(поддерживаются ogg/mp3/wav/aiff/flac)", "Экстрим (Ура)", "Загрузка...",
		"Песни не найдены.\n\nПоложите файлы TJA и аудио\nв папку tjafiles на SD-карте.", "Не удалось загрузить чарт", "песен", "START: Выход",
		"OK", "Назад", "Пропуск 5", "Выход", "Основное", "Детали", "Тайминг", "Кнопки", "Пауза", "Окно тайминга (с)",
		"Нажмите кнопку: Дон / Ка / Нет", "Поиск", "Часть названия или подзаголовка", "Ничего не найдено", "Сбросить поиск", "Превью песни",
		"Экран", "Название", "Полоса прогресса", "Счёт оценок", "Показывать во время игры", "Текст нот", "Закрыть", "Дан-и Додзё", "СДАНО",
		"СДАНО (ЗОЛОТО)", "НЕ СДАНО", "Шкала души", "ХОРОШО", "НОРМ", "ПЛОХО", "Очки", "Удары дроби", "Попадания", "Макс. комбо", "Башня",
		"Песня", "Чарт", "Точность", "ADLIB", "Бомбы", "В чарте нет WAVE", "Проверка песен...", "Обновление списка...", "Список песен обновлён",
		"ФУЛЛ КОМБО!", "Крестовина / касание — поворот  Ешьте ноты Ка!", "A / касание: ещё раз", "B: к выбору песни", "Дан", "Песня %d / %d",
		"Анимация нот", "Очки", "Обычные", "Шин-учи",
	},
	{	// ZH
		"ON", "OFF", "简单", "普通", "困难", "魔王", "自动", "速度", "x1", "x2", "x3", "x4", "隐身", "反转", "随机", "25%", "50%", "语言", "日本語", "English",
		"Español", "缓冲区大小", "重置", "显示FPS", "按键设置", "分数", "最大连击", "良", "可", "不可", "连打", "按START返回", "继续演奏", "从头开始", "返回选曲",
		"由于缺少 3ds/dspfirm.cdc\n无法播放声音。\n请运行 DSP1。", "找不到音乐文件", "不支持的音乐文件格式\n(支持 ogg/mp3/wav/aiff/flac)", "魔王(里)", "加载中...",
		"找不到歌曲\n\n请将TJA文件和音乐文件\n放入SD卡的 tjafiles 文件夹", "无法读取谱面", "首", "START: 退出", "确定", "返回", "跳过5首", "退出", "基本", "详细", "判定", "按键", "暂停",
		"判定范围(秒)", "点击按键切换 咚/咔/无", "搜索", "输入曲名或副标题的一部分", "没有找到", "取消搜索", "选曲时播放", "显示", "曲名", "进度条", "判定数", "演奏画面中显示的内容", "音符文字", "关闭", "段位道场",
		"合格", "金合格", "不合格", "魂条", "良的数量", "可的数量", "不可的数量", "分数", "连打数", "击打数", "最大连击", "太鼓塔", "曲", "谱面", "精度", "即兴", "炸弹", "谱面中没有 WAVE",
		"正在检查歌曲列表…", "正在更新歌曲列表…", "歌曲列表已更新", "全连击!", "十字键 / 触摸改变方向  吃掉咔音符吧", "A / 触摸: 再玩一次", "B: 返回选曲", "段位", "第%d首 / %d", "音符动画", "配分", "普通", "真打",
	},
	{	// TW
		"ON", "OFF", "簡單", "普通", "困難", "魔王", "自動", "速度", "x1", "x2", "x3", "x4", "隱身", "反轉", "隨機", "25%", "50%", "語言", "日本語", "English",
		"Español", "緩衝區大小", "重設", "顯示FPS", "按鍵設定", "分數", "最大連段", "良", "可", "不可", "連打", "按START返回", "繼續演奏", "從頭開始", "返回選曲",
		"由於缺少 3ds/dspfirm.cdc\n無法播放聲音。\n請執行 DSP1。", "找不到音樂檔案", "不支援的音樂檔案格式\n(支援 ogg/mp3/wav/aiff/flac)", "魔王(裏)", "讀取中...",
		"找不到歌曲\n\n請將TJA檔案和音樂檔案\n放入SD卡的 tjafiles 資料夾", "無法讀取譜面", "首", "START: 結束", "確定", "返回", "跳5首", "結束", "基本", "詳細", "判定", "按鍵", "暫停",
		"判定範圍(秒)", "點擊按鍵切換 咚/咔/無", "搜尋", "輸入曲名或副標題的一部分", "沒有找到", "取消搜尋", "選曲時播放", "顯示", "曲名", "進度條", "判定數", "演奏畫面中顯示的內容", "音符文字", "關閉", "段位道場",
		"合格", "金合格", "不合格", "魂槽", "良的數量", "可的數量", "不可的數量", "分數", "連打數", "擊打數", "最大連段", "太鼓塔", "曲", "譜面", "精度", "即興", "炸彈", "譜面中沒有 WAVE",
		"正在檢查歌曲列表…", "正在更新歌曲列表…", "歌曲列表已更新", "全連段!", "十字鍵 / 觸控改變方向  吃掉咔音符吧", "A / 觸控: 再玩一次", "B: 返回選曲", "段位", "第%d首 / %d", "音符動畫", "配分", "普通", "真打",
	},
	{	// KO
		"ON", "OFF", "쉬움", "보통", "어려움", "귀신", "자동", "속도", "x1", "x2", "x3", "x4", "스텔스", "반대로", "랜덤", "25%", "50%", "언어", "日本語", "English",
		"Español", "버퍼 크기", "초기화", "FPS 표시", "버튼 설정", "점수", "최대 콤보", "얼쑤", "좋다", "에구", "연타", "START를 눌러 돌아가기", "계속하기", "처음부터 다시", "곡 선택으로",
		"3ds/dspfirm.cdc가 없어서\n소리가 나지 않습니다.\nDSP1을 실행해 주세요.", "음악 파일을 찾을 수 없습니다", "지원하지 않는 음악 파일 형식입니다\n(ogg/mp3/wav/aiff/flac 지원)", "귀신(뒤)",
		"로딩 중...", "곡을 찾을 수 없습니다\n\nSD 카드의 tjafiles 폴더에\nTJA 파일과 음악 파일을 넣어 주세요", "채보를 읽을 수 없습니다", "곡", "START: 종료", "결정", "뒤로", "5곡 이동", "종료",
		"기본", "상세", "판정", "버튼", "일시정지", "판정 범위(초)", "버튼을 터치해서 쿵/딱/없음 전환", "검색", "곡명·부제목의 일부를 입력", "찾지 못했습니다", "검색 해제", "곡 미리 듣기", "표시", "곡명",
		"진행 바", "판정 수", "연주 화면에 표시할 항목", "노트 문자", "닫기", "단위도장", "합격", "금합격", "불합격", "혼 게이지", "얼쑤 수", "좋다 수", "에구 수", "점수", "연타 수", "친 수",
		"최대 콤보", "타워", "곡", "채보", "정확도", "애드리브", "폭탄", "채보에 WAVE가 없습니다", "곡 목록 확인 중…", "곡 목록 업데이트 중…", "곡 목록을 업데이트했습니다", "풀 콤보!",
		"십자 버튼 / 터치로 방향 전환  딱 노트를 먹자", "A / 터치: 다시 하기", "B: 곡 선택으로", "단위", "%d번째 곡 / %d", "음표 애니메이션", "점수 방식", "일반", "신우치",
	},
};

const char* tr(int id) {

	int lang = g_opt.lang;
	if (lang < 0 || lang >= LANG_NUM) lang = LANG_JP;
	if (id < 0 || id >= TEXT_NUM) return "";
	return TEXT_TABLE[lang][id];
}

static const char* LANG_CODE[LANG_NUM] = { "ja", "en", "es", "fr", "de", "it", "pt", "nl", "ru", "zh", "zh_tw", "ko" };
// 言語を選ぶ一覧に出す名前(その言語での名前)。簡体字と韓国語は本体の文字に無い字があるので画像で描く
static const char* LANG_NAME[LANG_NUM] = { "日本語", "English", "Español", "Français", "Deutsch", "Italiano", "Português",
	"Nederlands", "Русский", "简体中文", "繁體中文", "한국어" };

static int cur_lang() { return (g_opt.lang >= 0 && g_opt.lang < LANG_NUM) ? g_opt.lang : LANG_JP; }
const char* lang_code() { return LANG_CODE[cur_lang()]; }
const char* lang_code_fallback() { return cur_lang() == LANG_TW ? "zh" : NULL; }
std::string lang_key(const char* prefix, bool fallback) {
	const char* c = fallback ? lang_code_fallback() : lang_code();
	if (c == NULL) return std::string();
	std::string k = prefix;
	for (; *c; c++) k += (char)toupper((unsigned char)*c);
	return k;
}

// 本体の言語(初めて起動した時の言語)
static int system_lang() {
	u8 l = CFG_LANGUAGE_JP;
	if (R_FAILED(CFGU_GetSystemLanguage(&l))) return LANG_JP;
	switch (l) {
	case CFG_LANGUAGE_EN: return LANG_EN;
	case CFG_LANGUAGE_FR: return LANG_FR;
	case CFG_LANGUAGE_DE: return LANG_DE;
	case CFG_LANGUAGE_IT: return LANG_IT;
	case CFG_LANGUAGE_ES: return LANG_ES;
	case CFG_LANGUAGE_ZH: return LANG_ZH;
	case CFG_LANGUAGE_KO: return LANG_KO;
	case CFG_LANGUAGE_NL: return LANG_NL;
	case CFG_LANGUAGE_PT: return LANG_PT;
	case CFG_LANGUAGE_RU: return LANG_RU;
	case CFG_LANGUAGE_TW: return LANG_TW;
	default: return LANG_JP;
	}
}

static void reset_keymap() {
	for (int i = 0; i < KEYMAP_NUM; i++) g_opt.keymap[i] = KEYMAP_DEFAULT[i];
}

void option_init_default() {

	g_opt.lang = LANG_JP;
	g_opt.buffer_size = DEFAULT_BUFFER_SIZE;
	g_opt.autoplay = false;
	g_opt.stealth = false;
	g_opt.swap = false;
	g_opt.disp_fps = false;
	g_opt.preview = true;
	g_opt.disp_title = true;
	g_opt.disp_progress = true;
	g_opt.disp_judge_count = true;
	g_opt.disp_senote = true;
	g_opt.note_anim = true;
	g_opt.shinuchi = false;
	g_opt.last_song.clear();
	g_opt.random = 0;
	g_opt.speed = 1.0;
	g_opt.offset = 0;
	g_opt.judge_perfect = DEFAULT_JUDGE_RANGE_PERFECT;
	g_opt.judge_nice = DEFAULT_JUDGE_RANGE_NICE;
	g_opt.judge_bad = DEFAULT_JUDGE_RANGE_BAD;
	reset_keymap();
}

// 不正な値を補正
static void sanitize() {

	if (g_opt.lang < 0 || g_opt.lang >= LANG_NUM) g_opt.lang = LANG_JP;
	if (g_opt.buffer_size < MIN_BUFFER_SIZE) g_opt.buffer_size = MIN_BUFFER_SIZE;
	if (g_opt.buffer_size > MAX_BUFFER_SIZE) g_opt.buffer_size = MAX_BUFFER_SIZE;
	if (!(g_opt.speed >= 0.5 && g_opt.speed <= 10.0)) g_opt.speed = 1.0;
	if (!(g_opt.random >= 0 && g_opt.random <= 1.0)) g_opt.random = 0;
	if (!(g_opt.offset >= -10.0 && g_opt.offset <= 10.0)) g_opt.offset = 0;
	if (!(g_opt.judge_perfect > 0 && g_opt.judge_perfect < 1.0)) g_opt.judge_perfect = DEFAULT_JUDGE_RANGE_PERFECT;
	if (!(g_opt.judge_nice > 0 && g_opt.judge_nice < 1.0)) g_opt.judge_nice = DEFAULT_JUDGE_RANGE_NICE;
	if (!(g_opt.judge_bad > 0 && g_opt.judge_bad < 1.0)) g_opt.judge_bad = DEFAULT_JUDGE_RANGE_BAD;
	// 良 ≦ 可 ≦ 不可 にそろえる(逆だと、可や不可にならないまま見逃しになる)
	if (g_opt.judge_nice < g_opt.judge_perfect) g_opt.judge_nice = g_opt.judge_perfect;
	if (g_opt.judge_bad < g_opt.judge_nice) g_opt.judge_bad = g_opt.judge_nice;
	for (int i = 0; i < KEYMAP_NUM; i++) {
		if (g_opt.keymap[i] < KEYMAP_NONE || g_opt.keymap[i] > KEYMAP_KATSU) g_opt.keymap[i] = KEYMAP_DEFAULT[i];
	}
}

static int json_get_int(json_t* root, const char* key, int def) {
	json_t* v = json_object_get(root, key);
	// int に入らない値は def(その後 sanitize で範囲に収める)
	if (json_is_integer(v)) {
		json_int_t x = json_integer_value(v);
		return (x >= -1000000000 && x <= 1000000000) ? (int)x : def;
	}
	if (json_is_real(v)) {
		double x = json_real_value(v);
		return (x >= -1e9 && x <= 1e9) ? (int)x : def;
	}
	return def;
}

static double json_get_real(json_t* root, const char* key, double def) {
	json_t* v = json_object_get(root, key);
	if (json_is_number(v)) return json_number_value(v);
	return def;
}

static std::string json_get_string(json_t* root, const char* key, const std::string& def) {
	json_t* v = json_object_get(root, key);
	return json_is_string(v) ? std::string(json_string_value(v)) : def;
}

static bool json_get_bool(json_t* root, const char* key, bool def) {
	json_t* v = json_object_get(root, key);
	if (json_is_boolean(v)) return json_is_true(v);
	return def;
}

void option_load() {

	option_init_default();

	json_error_t err;
	json_t* root = json_load_file(SETTING_FILE, 0, &err);
	// 設定ファイルが無い(初めての起動)か言語が書かれていなければ、本体の言語にする
	if (root == NULL || !json_is_object(root) || json_object_get(root, "lang") == NULL) g_opt.lang = system_lang();
	if (root != NULL && json_is_object(root)) {

		g_opt.lang = json_get_int(root, "lang", g_opt.lang);
		g_opt.buffer_size = json_get_int(root, "buffer_size", g_opt.buffer_size);
		g_opt.autoplay = json_get_bool(root, "isAuto", g_opt.autoplay);
		g_opt.stealth = json_get_bool(root, "isStelth", g_opt.stealth);
		g_opt.swap = json_get_bool(root, "isSwap", g_opt.swap);
		g_opt.disp_fps = json_get_bool(root, "dispFps", g_opt.disp_fps);
		g_opt.preview = json_get_bool(root, "preview", g_opt.preview);
		g_opt.disp_title = json_get_bool(root, "dispTitle", g_opt.disp_title);
		g_opt.disp_progress = json_get_bool(root, "dispProgress", g_opt.disp_progress);
		g_opt.disp_judge_count = json_get_bool(root, "dispJudgeCount", g_opt.disp_judge_count);
		g_opt.disp_senote = json_get_bool(root, "dispSENote", g_opt.disp_senote);
		g_opt.note_anim = json_get_bool(root, "noteAnim", g_opt.note_anim);
		g_opt.shinuchi = json_get_bool(root, "shinuchi", g_opt.shinuchi);
		g_opt.last_song = json_get_string(root, "last_song", g_opt.last_song);
		g_opt.random = json_get_real(root, "random", g_opt.random);
		g_opt.speed = json_get_real(root, "speed", g_opt.speed);
		g_opt.offset = json_get_real(root, "offset", g_opt.offset);
		for (int i = 0; i < KEYMAP_NUM; i++) g_opt.keymap[i] = json_get_int(root, KEYMAP_JSON[i], g_opt.keymap[i]);
		g_opt.judge_perfect = json_get_int(root, "judge_range_perfect", (int)lround(g_opt.judge_perfect * 1000)) / 1000.0;
		g_opt.judge_nice = json_get_int(root, "judge_range_nice", (int)lround(g_opt.judge_nice * 1000)) / 1000.0;
		g_opt.judge_bad = json_get_int(root, "judge_range_bad", (int)lround(g_opt.judge_bad * 1000)) / 1000.0;
		sanitize();
		g_saved = g_opt;
		g_saved_valid = true;
	}
	else {
		sanitize();
		g_saved_valid = false;	// ファイルが無い/壊れている → 次の保存時に作り直す
	}
	if (root) json_decref(root);
}

static bool options_equal(const Options& a, const Options& b) {

	if (a.lang != b.lang || a.buffer_size != b.buffer_size || a.autoplay != b.autoplay || a.stealth != b.stealth ||
		a.swap != b.swap || a.disp_fps != b.disp_fps || a.preview != b.preview || a.disp_title != b.disp_title || a.disp_progress != b.disp_progress || a.disp_judge_count != b.disp_judge_count || a.disp_senote != b.disp_senote || a.note_anim != b.note_anim || a.shinuchi != b.shinuchi || a.last_song != b.last_song || a.random != b.random || a.speed != b.speed ||
		a.offset != b.offset || a.judge_perfect != b.judge_perfect || a.judge_nice != b.judge_nice || a.judge_bad != b.judge_bad) return false;
	for (int i = 0; i < KEYMAP_NUM; i++) if (a.keymap[i] != b.keymap[i]) return false;
	return true;
}

void option_save_if_changed() {

	if (g_saved_valid && options_equal(g_opt, g_saved)) return;

	json_t* root = json_object();
	if (root == NULL) return;
	json_object_set_new(root, "lang", json_integer(g_opt.lang));
	json_object_set_new(root, "buffer_size", json_integer(g_opt.buffer_size));
	json_object_set_new(root, "isAuto", json_boolean(g_opt.autoplay));
	json_object_set_new(root, "isStelth", json_boolean(g_opt.stealth));
	json_object_set_new(root, "isSwap", json_boolean(g_opt.swap));
	json_object_set_new(root, "dispFps", json_boolean(g_opt.disp_fps));
	json_object_set_new(root, "preview", json_boolean(g_opt.preview));
	json_object_set_new(root, "dispTitle", json_boolean(g_opt.disp_title));
	json_object_set_new(root, "dispProgress", json_boolean(g_opt.disp_progress));
	json_object_set_new(root, "dispJudgeCount", json_boolean(g_opt.disp_judge_count));
	json_object_set_new(root, "dispSENote", json_boolean(g_opt.disp_senote));
	json_object_set_new(root, "noteAnim", json_boolean(g_opt.note_anim));
	json_object_set_new(root, "shinuchi", json_boolean(g_opt.shinuchi));
	json_object_set_new(root, "last_song", json_string(g_opt.last_song.c_str()));
	json_object_set_new(root, "random", json_real(g_opt.random));
	json_object_set_new(root, "speed", json_real(g_opt.speed));
	json_object_set_new(root, "offset", json_real(g_opt.offset));
	for (int i = 0; i < KEYMAP_NUM; i++) json_object_set_new(root, KEYMAP_JSON[i], json_integer(g_opt.keymap[i]));
	json_object_set_new(root, "judge_range_perfect", json_integer(lround(g_opt.judge_perfect * 1000)));
	json_object_set_new(root, "judge_range_nice", json_integer(lround(g_opt.judge_nice * 1000)));
	json_object_set_new(root, "judge_range_bad", json_integer(lround(g_opt.judge_bad * 1000)));

	// 一時ファイルに書いてから置き換える(書き込み途中で電源が切れても設定ファイルが壊れないように)
	const char* tmp = SETTING_FILE ".tmp";
	if (json_dump_file(root, tmp, 0) == 0) {
		remove(SETTING_FILE);
		if (rename(tmp, SETTING_FILE) == 0) {
			g_saved = g_opt;
			g_saved_valid = true;
		}
	}
	json_decref(root);
}

// ---------------------------------------------------------------- 下画面UI

#define OPT_TEXT_SIZE 0.5f
#define TAB_H     28.0f
#define ROW_Y0    36.0f
#define ROW_STEP  30.0f
#define CTRL_X    112.0f
#define CTRL_W    200.0f

static bool input_number(int max_digits, bool dot, bool minus, double* out) {

	SwkbdState swkbd;
	char buf[32];
	memset(buf, 0, sizeof(buf));
	swkbdInit(&swkbd, SWKBD_TYPE_NUMPAD, 2, max_digits);
	swkbdSetValidation(&swkbd, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	swkbdSetFeatures(&swkbd, SWKBD_FIXED_WIDTH);
	if (dot && minus) swkbdSetNumpadKeys(&swkbd, L'.', L'-');
	else if (dot) swkbdSetNumpadKeys(&swkbd, L'.', 0);
	else if (minus) swkbdSetNumpadKeys(&swkbd, L'-', 0);
	SwkbdButton button = swkbdInputText(&swkbd, buf, sizeof(buf));
	if (button != SWKBD_BUTTON_CONFIRM) return false;	// キャンセル時は変更しない
	char* end = NULL;
	double v = strtod(buf, &end);
	if (end == buf || !isfinite(v)) return false;
	*out = v;
	return true;
}

// ---- 数値入力のキーボードは描画フレームの外で開く(フレームの途中で開くと固まる)
enum NUM_FIELD { NF_NONE = -1, NF_BUFFER, NF_SPEED, NF_OFFSET, NF_JUDGE0, NF_JUDGE1, NF_JUDGE2 };
static int g_num_req = NF_NONE;

bool option_handle_input() {

	if (g_num_req == NF_NONE) return false;
	int f = g_num_req;
	g_num_req = NF_NONE;
	select_preview_stop();		// キーボード表示中は選曲画面の曲を止める
	double v;
	switch (f) {
	case NF_BUFFER:
		if (input_number(6, false, false, &v)) {
			int b = (int)v;
			if (b < MIN_BUFFER_SIZE) b = MIN_BUFFER_SIZE;
			if (b > MAX_BUFFER_SIZE) b = MAX_BUFFER_SIZE;
			g_opt.buffer_size = b;
		}
		break;
	case NF_SPEED:
		if (input_number(5, true, false, &v)) {
			if (v > 10.0) v = 10.0;
			if (v < 0.5) v = 0.5;
			g_opt.speed = v;
		}
		break;
	case NF_OFFSET:
		if (input_number(5, true, true, &v)) {
			if (v > 10.0) v = 10.0;
			if (v < -10.0) v = -10.0;
			g_opt.offset = v;
		}
		break;
	case NF_JUDGE0:
	case NF_JUDGE1:
	case NF_JUDGE2: {
		double* ranges[3] = { &g_opt.judge_perfect, &g_opt.judge_nice, &g_opt.judge_bad };
		if (input_number(5, true, false, &v) && v > 0 && v < 1.0) {
			*ranges[f - NF_JUDGE0] = v;
			// 入れた値を基準に、ほかの幅を 良 ≦ 可 ≦ 不可 にそろえる
			for (int i = 0; i < 3; i++) {
				if (i < f - NF_JUDGE0 && *ranges[i] > v) *ranges[i] = v;
				if (i > f - NF_JUDGE0 && *ranges[i] < v) *ranges[i] = v;
			}
		}
		break;
	}
	}
	return true;
}

static void cycle_keymap(int* v) {
	*v = (*v == KEYMAP_DON) ? KEYMAP_KATSU : (*v == KEYMAP_KATSU) ? KEYMAP_NONE : KEYMAP_DON;
}

// ボタン割り当て(ドン/カツ)の丸ボタン。タッチで切り替え
static void keymap_button(float x, float y, const char* label, int id, const touchPosition& tp, u32 kDown) {

	int v = g_opt.keymap[id];
	float cx = x + 8, cy = y + 10;
	int col = v == KEYMAP_DON ? UI_ACCENT : (v == KEYMAP_KATSU ? UI_ACCENT2 : UI_PANEL_HI);
	draw_circle(cx, cy, 12, 0xFFFFFF, 0.9f);
	draw_circle(cx, cy, 10.5f, col);
	if (label) draw_text(cx, cy - 7, 0.45f, UI_TEXT, label, ALIGN_CENTER);
	if ((kDown & KEY_TOUCH) && hit_rect(tp, cx - 13, cy - 13, 26, 26)) cycle_keymap(&g_opt.keymap[id]);
}

// ラベル + セグメント切り替え。タッチされた項目の番号を返す(なければ -1)
static int row_choices(int row, const char* label, const char** names, const bool* on, int n,
	const touchPosition& tp, u32 kDown) {

	float y = ROW_Y0 + ROW_STEP * row;
	draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, label, CTRL_X - 16);
	draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
	float sw = CTRL_W / n;
	int touched = -1;
	for (int i = 0; i < n; i++) {
		float x = CTRL_X + sw * i;
		if (on[i]) draw_round_rect(x + 2, y + 2, sw - 4, 20, 10, UI_ACCENT);
		draw_text_fit(x + sw / 2, y + 5, 0.45f, on[i] ? UI_TEXT : UI_TEXT_SUB, names[i], sw - 8, ALIGN_CENTER);
		if ((kDown & KEY_TOUCH) && hit_rect(tp, x, y - 3, sw, 30)) touched = i;
	}
	return touched;
}

// ラベル + 値(タッチで入力) + リセット
static void row_value(int row, const char* label, const char* value, bool* touch_value, bool* touch_reset,
	const touchPosition& tp, u32 kDown) {

	float y = ROW_Y0 + ROW_STEP * row;
	draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, label, CTRL_X - 16);
	const float vw = 124;
	draw_round_rect(CTRL_X, y, vw, 24, 12, UI_PANEL);
	draw_text(CTRL_X + vw / 2, y + 4, 0.5f, UI_TEXT, value, ALIGN_CENTER);
	*touch_value = (kDown & KEY_TOUCH) && hit_rect(tp, CTRL_X, y - 3, vw, 30);
	*touch_reset = ui_button(CTRL_X + vw + 6, y, CTRL_W - vw - 6, 24, tr(TEXT_RESET), false, tp, kDown, 0.42f);
}

// 言語の名前を描く(簡体字と韓国語は画像)
static void draw_lang_name(int lang, float cx, float y, float size, int color, float max_w, float alpha = 1.0f) {
	if (lang == LANG_ZH || lang == LANG_KO) {
		int id = lang == LANG_ZH ? SPRITE_LANG_ZH : SPRITE_LANG_KO;
		draw_sprite_ex(id, cx, y + 8, 1.0f, alpha, 0.5f, 0.5f);
		return;
	}
	draw_text_fit(cx, y, size, color, LANG_NAME[lang], max_w, ALIGN_CENTER);
}

static bool g_lang_menu = false;	// 言語の一覧を開いている

// 言語の一覧(タッチで選ぶ。外をタッチすると閉じる)
static void lang_menu(const touchPosition& tp, u32 kDown) {
	const int cols = 3, rows = (LANG_NUM + cols - 1) / cols;
	const float iw = 96, ih = 30, gap = 4;
	const float pw = cols * iw + (cols - 1) * gap + 16, ph = rows * ih + (rows - 1) * gap + 16;
	const float px = (BOTTOM_WIDTH - pw) / 2, py = (BOTTOM_HEIGHT - ph) / 2;
	draw_rect(0, 0, BOTTOM_WIDTH, BOTTOM_HEIGHT, 0x000000, 0.55f);
	draw_round_rect(px, py, pw, ph, 10, UI_PANEL_HI);
	bool touched_item = false;
	for (int i = 0; i < LANG_NUM; i++) {
		float x = px + 8 + (i % cols) * (iw + gap), y = py + 8 + (i / cols) * (ih + gap);
		bool on = (g_opt.lang == i);
		draw_round_rect(x, y, iw, ih, 8, on ? UI_ACCENT : UI_PANEL);
		draw_lang_name(i, x + iw / 2, y + 7, 0.45f, on ? UI_TEXT : UI_TEXT_SUB, iw - 8, on ? 1.0f : 0.75f);
		if ((kDown & KEY_TOUCH) && hit_rect(tp, x, y, iw, ih)) {
			g_opt.lang = i;
			touched_item = true;
		}
	}
	if (touched_item || (kDown & KEY_TOUCH)) g_lang_menu = false;
}

void option_draw(const touchPosition& tp, u32 kDown_in) {

	char buf[64];
	int t;
	// 言語の一覧を開いている間は、後ろの項目はタッチに反応させない
	const bool menu = g_lang_menu;
	u32 kDown = menu ? 0 : kDown_in;

	ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);

	switch (g_page) {
	case 1: {
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.autoplay, g_opt.autoplay };
			t = row_choices(0, tr(TEXT_AUTO), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.autoplay = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_X1), tr(TEXT_X2), tr(TEXT_X3), tr(TEXT_X4) };
			bool on[] = { g_opt.speed == 1.0, g_opt.speed == 2.0, g_opt.speed == 3.0, g_opt.speed == 4.0 };
			t = row_choices(1, tr(TEXT_SPEED), n, on, 4, tp, kDown);
			if (t >= 0) g_opt.speed = t + 1.0;
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.stealth, g_opt.stealth };
			t = row_choices(2, tr(TEXT_STELTH), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.stealth = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.swap, g_opt.swap };
			t = row_choices(3, tr(TEXT_SWAP), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.swap = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_R25), tr(TEXT_R50) };
			bool on[] = { g_opt.random == 0, g_opt.random == 0.25, g_opt.random == 0.5 };
			t = row_choices(4, tr(TEXT_RANDOM), n, on, 3, tp, kDown);
			if (t == 0) g_opt.random = 0;
			else if (t == 1) g_opt.random = 0.25;
			else if (t == 2) g_opt.random = 0.5;
		}
		{	// 言語: 今の言語を表示し、タッチで一覧を開く
			float y = ROW_Y0 + ROW_STEP * 5;
			draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(TEXT_LANG), CTRL_X - 16);
			draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
			draw_lang_name(cur_lang(), CTRL_X + CTRL_W / 2 - 8, y + 5, 0.45f, UI_TEXT, CTRL_W - 40);
			draw_text(CTRL_X + CTRL_W - 16, y + 5, 0.4f, UI_TEXT_SUB, "▼", ALIGN_CENTER);
			if ((kDown & KEY_TOUCH) && hit_rect(tp, CTRL_X, y - 3, CTRL_W, 30)) g_lang_menu = true;
		}
		break;
	}
	case 2: {
		bool tv, trs;

		snprintf(buf, sizeof(buf), "%d", g_opt.buffer_size);
		row_value(0, tr(TEXT_BUFFERSIZE), buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_BUFFER;
		if (trs) g_opt.buffer_size = DEFAULT_BUFFER_SIZE;

		snprintf(buf, sizeof(buf), "%.2f", g_opt.speed);
		row_value(1, tr(TEXT_SPEED), buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_SPEED;
		if (trs) g_opt.speed = 1.0;

		if (g_opt.offset == 0) snprintf(buf, sizeof(buf), "±%.2f", g_opt.offset);
		else snprintf(buf, sizeof(buf), "%+.2f", g_opt.offset);
		row_value(2, "offset", buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_OFFSET;
		if (trs) g_opt.offset = 0;

		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.disp_fps, g_opt.disp_fps };
			t = row_choices(3, tr(TEXT_DISP_FPS), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.disp_fps = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.preview, g_opt.preview };
			t = row_choices(4, tr(TEXT_PREVIEW), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.preview = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_SCORE_NORMAL), tr(TEXT_SCORE_SHINUCHI) };
			bool on[] = { !g_opt.shinuchi, g_opt.shinuchi };
			t = row_choices(5, tr(TEXT_SCORE_MODE), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.shinuchi = (t == 1);
		}
		break;
	}
	case 3: {
		bool tv, trs;
		double* ranges[3] = { &g_opt.judge_perfect, &g_opt.judge_nice, &g_opt.judge_bad };
		const double defaults[3] = { DEFAULT_JUDGE_RANGE_PERFECT, DEFAULT_JUDGE_RANGE_NICE, DEFAULT_JUDGE_RANGE_BAD };
		const int labels[3] = { TEXT_PERFECT, TEXT_NICE, TEXT_BAD };
		draw_text(10, ROW_Y0 + ROW_STEP * 3 + 6, 0.42f, UI_TEXT_SUB, tr(TEXT_JUDGE_HINT));
		for (int i = 0; i < 3; i++) {
			snprintf(buf, sizeof(buf), "%.3f", *ranges[i]);
			row_value(i, tr(labels[i]), buf, &tv, &trs, tp, kDown);
			if (tv) g_num_req = NF_JUDGE0 + i;
			if (trs) *ranges[i] = defaults[i];
		}
		break;
	}
	case 4: {
		const float oy = 30;	// タブの分だけ下げる
		draw_text(BOTTOM_WIDTH / 2, oy + 2, 0.4f, UI_TEXT_SUB, tr(TEXT_KEYS_HINT), ALIGN_CENTER);
		if (ui_button(BOTTOM_WIDTH / 2 - 40, oy + 104, 80, 22, tr(TEXT_RESET), false, tp, kDown, 0.42f)) reset_keymap();

		// ABXY
		int k = 28;
		keymap_button(280, oy + 140, "A", KM_A, tp, kDown);
		keymap_button(280 - k, oy + 140 + k, "B", KM_B, tp, kDown);
		keymap_button(280 - 2 * k, oy + 140, "Y", KM_Y, tp, kDown);
		keymap_button(280 - k, oy + 140 - k, "X", KM_X, tp, kDown);

		// 十字キー
		draw_round_rect(50, oy + 120, 26, 78, 5, UI_PANEL);
		draw_round_rect(24, oy + 146, 78, 26, 5, UI_PANEL);
		k = 26;
		keymap_button(81, oy + 149, "→", KM_DRIGHT, tp, kDown);
		keymap_button(81 - k, oy + 149 + k, "↓", KM_DDOWN, tp, kDown);
		keymap_button(81 - 2 * k, oy + 149, "←", KM_DLEFT, tp, kDown);
		keymap_button(81 - k, oy + 149 - k, "↑", KM_DUP, tp, kDown);

		// スライドパッド
		draw_circle(63, oy + 70, 36, UI_PANEL);
		keymap_button(82, oy + 60, "→", KM_CPAD_RIGHT, tp, kDown);
		keymap_button(82 - 27, oy + 60 + 27, "↓", KM_CPAD_DOWN, tp, kDown);
		keymap_button(82 - 54, oy + 60, "←", KM_CPAD_LEFT, tp, kDown);
		keymap_button(82 - 27, oy + 60 - 27, "↑", KM_CPAD_UP, tp, kDown);

		// Cスティック
		draw_circle(253, oy + 70, 24, UI_PANEL);
		k = 20;
		keymap_button(265, oy + 60, "→", KM_CSTICK_RIGHT, tp, kDown);
		keymap_button(265 - k, oy + 60 + k, "↓", KM_CSTICK_DOWN, tp, kDown);
		keymap_button(265 - 2 * k, oy + 60, "←", KM_CSTICK_LEFT, tp, kDown);
		keymap_button(265 - k, oy + 60 - k, "↑", KM_CSTICK_UP, tp, kDown);

		// L ZL ZR R
		keymap_button(108, oy + 30, "L", KM_L, tp, kDown);
		keymap_button(138, oy + 30, "ZL", KM_ZL, tp, kDown);
		keymap_button(168, oy + 30, "ZR", KM_ZR, tp, kDown);
		keymap_button(198, oy + 30, "R", KM_R, tp, kDown);
		break;
	}
	case 5: {
		bool* flags[5] = { &g_opt.disp_senote, &g_opt.note_anim, &g_opt.disp_title, &g_opt.disp_progress, &g_opt.disp_judge_count };
		const int labels[5] = { TEXT_DISP_SENOTE, TEXT_DISP_NOTE_ANIM, TEXT_DISP_TITLE, TEXT_DISP_PROGRESS, TEXT_DISP_JUDGE_COUNT };
		for (int i = 0; i < 5; i++) {
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !*flags[i], *flags[i] };
			t = row_choices(i, tr(labels[i]), n, on, 2, tp, kDown);
			if (t >= 0) *flags[i] = (t == 1);
		}
		draw_text(10, ROW_Y0 + ROW_STEP * 5 + 6, 0.42f, UI_TEXT_SUB, tr(TEXT_DISP_HINT));
		break;
	}
	}

	// タブ
	const int tabs[MAX_OPTION_PAGE] = { TEXT_TAB_BASIC, TEXT_TAB_DETAIL, TEXT_TAB_JUDGE, TEXT_TAB_KEYS, TEXT_TAB_DISPLAY };
	draw_rect(0, 0, BOTTOM_WIDTH, TAB_H, 0x000000, 0.35f);
	float tw = BOTTOM_WIDTH / (float)MAX_OPTION_PAGE;
	for (int i = 0; i < MAX_OPTION_PAGE; i++) {
		bool on = (g_page == i + 1);
		draw_text_fit(tw * i + tw / 2, 6, 0.5f, on ? UI_TEXT : UI_TEXT_DIM, tr(tabs[i]), tw - 8, ALIGN_CENTER);
		if (on) draw_round_rect(tw * i + 14, TAB_H - 4, tw - 28, 3, 1.5f, UI_ACCENT);
		if ((kDown & KEY_TOUCH) && hit_rect(tp, tw * i, 0, tw, TAB_H + 4)) g_page = i + 1;
	}
	snprintf(buf, sizeof(buf), "ver%s", VERSION);
	draw_text(BOTTOM_WIDTH - 6, BOTTOM_HEIGHT - 14, 0.38f, UI_TEXT_DIM, buf, ALIGN_RIGHT);

	if (menu) lang_menu(tp, kDown_in);
}
