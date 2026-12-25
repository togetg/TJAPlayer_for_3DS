#include "option.h"
#include "util.h"
#include "draw.h"
#include "ui.h"
#include "select.h"
#include "audio.h"
#include "donchan.h"
#include "tone.h"
#include "noteskin.h"
#include "bgskin.h"
#include "dancer.h"
#include <jansson.h>
#include <algorithm>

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
		"ON", "OFF", "かんたん", "ふつう", "むずかしい", "おに", "オート", "ノーツのはやさ", "x1", "x2", "x3", "x4", "ステルス", "あべこべ", "ランダム", "25%", "50%", "言語", "日本語",
		"English", "Español", "バッファサイズ", "リセット", "fps表示", "ボタン割り当て", "スコア", "最大コンボ数", "良", "可", "不可", "連打数", "STARTボタンを押して戻る", "演奏を続ける",
		"はじめからやり直す", "曲選択に戻る", "3ds/dspfirm.cdc がないため\n音が流れません。\nDSP1 を起動してください。", "音楽ファイルが見つかりません",
		"対応していない形式の音楽ファイルです\n(ogg/mp3/wav/aiff/flac に対応)", "おに(裏)", "Now Loading...", "曲が見つかりません\n\nSDカードの tjafiles フォルダに\nTJAファイルと音源を入れてください",
		"譜面を読み込めませんでした", "曲", "START: 終了", "決定", "戻る", "5曲移動", "終了", "基本", "詳細", "判定", "キー", "ポーズ", "判定の幅(秒)", "ボタンをタッチしてドン/カツ/なしを切り替え", "検索",
		"曲名・サブタイトルの一部を入力", "見つかりませんでした", "検索を解除", "選曲中の曲再生", "表示", "曲名", "進捗バー", "判定数", "演奏画面に表示するもの", "ノーツの文字", "閉じる", "段位道場", "合格", "金合格",
		"不合格", "魂ゲージ", "良の数", "可の数", "不可の数", "スコア", "連打数", "叩けた数", "最大コンボ", "タワー", "曲", "譜面", "精度", "アドリブ", "爆弾", "譜面に WAVE が書かれていません",
		"曲リストを確認中…", "曲リストを更新中…", "曲リストを更新しました", "フルコンボ!", "十字キー / タッチで向きを変える  カツを食べよう", "A / タッチ: もう一度", "B: 選曲画面に戻る", "段位", "%d曲目 / %d",
		"ノーツの表情", "配点", "通常", "真打", "プレイヤー", "特殊", "とっくん", "かんぺき", "ドロン", "ヒドゥン", "フラッシュライト", "タイマー", "タイマー(激辛)", "厳密", "無難", "雪崩", "掃海",
		"ダイナミックビート", "タイト", "練習モード", "小節", "曲のはやさ", "しおり", "分岐", "自動", "普通", "玄人", "達人", "←→: 小節  L/R: 5小節  ↑↓: 曲のはやさ  X: しおり  Y: 次のしおり",
		"分岐ガイド", "次の分岐まで %d 小節", "分岐の条件なし", "オフセット調整", "音に合わせてドンを叩いてください", "保存", "ずれ %+d ms(%d 回)", "開始", "特殊な遊び方をしません",
		"不可(見逃しを含む)を出すと\n最初からやり直します", "不可を出すと、そこで演奏が終わります\n(クリア失敗)", "音符を隠します\n(ドン・カツの文字は出ます)", "音符も文字も隠します", "音符が判定枠に近づくと\n消えていきます",
		"判定枠のまわりしか見えません\nコンボが増えると見える範囲が狭くなります", "25秒たつと演奏が終わります\n良・可を出すと時間がのびます", "タイマーと同じですが\n時間がのびにくくなります", "可が不可になります", "可が良になります",
		"音符ごとに流れる速さが\nばらばらになります", "音符の一部が爆弾になります\n爆弾は叩かないでください", "うまく叩けると曲が速くなり(最大2倍)\nミスすると元の速さへ戻っていきます", "音符がない所で叩くと\n不可になります",
		"ポーズで小節を選んで練習できます\n曲の速さ・しおり・分岐も変えられます(記録なし)", "キーボードを開いています…", "再開時のカウント", "効果音の差し替え", "操作ガイド", "おまかせ", "すべての曲", "差し替えた効果音",
		"差し替える効果音がありません", "お気に入り", "お気に入りに追加しました", "お気に入りから外しました", "キャラクター", "踊り子", "下", "上", "音色", "ノーツ", "背景", "閉じる", "並べ替え", "フォルダ順", "曲名順",
		"サブタイトル順", "★が高い順", "★が低い順", "大音符の%s", "良の割合", "大連打の打数", "風船の打数", "くす玉の打数", "%s以上", "%s未満", "%s以下", "ちょうど%s", "%sより多い", "%s以外", "固定",
		"分岐終了",
	},
	{	// EN
		"ON", "OFF", "Easy", "Normal", "Hard", "Extreme", "Auto", "Note speed", "x1", "x2", "x3", "x4", "Vanish", "Inverse", "Random", "25%",
		"50%", "Language", "日本語", "English", "Español", "Buffer size", "Reset", "Show FPS", "Button mapping", "Score", "Max combo", "GOOD", "OK",
		"BAD", "Drumroll", "Press START to return", "Continue", "Retry", "Back to song select",
		"No sound because\n3ds/dspfirm.cdc is missing.\nPlease run DSP1.", "Sound file not found",
		"Unsupported sound file format\n(ogg/mp3/wav/aiff/flac are supported)", "Extreme (Ura)", "Now Loading...",
		"No songs found.\n\nPut TJA files and sound files in\nthe tjafiles folder on the SD card.", "Failed to load the chart", "songs",
		"START: Exit", "OK", "Back", "Skip 5", "Exit", "Basic", "Detail", "Judge", "Keys", "Paused", "Timing window (sec)",
		"Tap a button to cycle Don / Ka / None", "Search", "Part of the title or subtitle", "No matching songs", "Clear search", "Song preview",
		"Display", "Song title", "Progress bar", "Judge count", "Shown on the play screen", "Note text", "Close", "Dan-i Dojo", "PASS",
		"GOLD PASS", "FAILED", "Soul gauge", "GOODs", "OKs", "BADs", "Score", "Drumroll hits", "Hits", "Max combo", "Tower", "Song", "Chart",
		"Accuracy", "ADLIB", "Bombs", "The chart has no WAVE", "Checking songs...", "Updating song list...", "Song list updated", "FULL COMBO!",
		"D-Pad / touch to turn  Eat the Ka notes!", "A / touch: play again", "B: back to song select", "Dan", "Song %d / %d", "Note animation",
		"Scoring", "Normal", "Shin-uchi", "Player", "Special", "Training", "Perfect", "Invisible", "Hidden", "Flashlight", "Timed",
		"Timed (Hard)", "Just", "Safe", "Avalanche", "Minesweeper", "Dynamic Beat", "Tight", "Practice", "Measure", "Song speed", "Bookmark",
		"Branch", "Auto", "Normal", "Expert", "Master", "←→: measure  L/R: 5 measures  ↑↓: song speed  X: bookmark  Y: next bookmark",
		"Branch guide", "%d measures to the next branch", "No branch condition", "Offset calibration", "Hit Don in time with the sound", "Save",
		"Offset %+d ms (%d hits)", "Start", "No special rules", "A BAD (including misses)\nrestarts the song",
		"A BAD ends the song\n(clear failed)", "Hides the notes\n(note names stay visible)", "Hides the notes and note names",
		"Notes fade out as they\napproach the judge circle", "You can only see around the judge circle\nThe light shrinks as your combo grows",
		"The song ends after 25 seconds\nGOOD and OK hits add time", "Like Timed, but hits\nadd less time", "OK becomes BAD", "OK becomes GOOD",
		"Each note scrolls\nat a random speed", "Some notes become bombs\nDon't hit the bombs",
		"Playing well speeds the song up (up to x2)\nMistakes bring it back to normal", "Hitting where there is no note\ncounts as BAD",
		"Pause to pick a measure to practice\nChange speed, bookmarks and branch (not saved)", "Opening the keyboard…", "Resume countdown",
		"Custom sound effects", "Button guide", "Random Song", "All songs", "Custom sounds loaded", "No custom sounds found", "Favorites",
		"Added to favorites", "Removed from favorites", "Character", "Dancers", "Bottom", "Top", "Drum sound", "Notes", "Background", "Close",
		"Sort", "Folder order", "Title", "Subtitle", "★ High to low", "★ Low to high", "%s (big notes)", "GOOD rate", "Big drumroll hits",
		"Balloon hits", "Kusudama hits", ">= %s", "< %s", "<= %s", "= %s", "> %s", "!= %s", "locked", "No more branches",
	},
	{	// ES
		"ON", "OFF", "Fácil", "Normal", "Difícil", "Extremo", "Auto", "Velocidad de notas", "x1", "x2", "x3", "x4", "Invisible", "Inversa",
		"Aleatorio", "25%", "50%", "Idioma", "日本語", "English", "Español", "Tamaño del búfer", "Restablecer", "Mostrar FPS",
		"Asignación de botones", "Puntuación", "Combo máximo", "BIEN", "OK", "MAL", "Redoble", "Pulsa START para volver", "Continuar",
		"Reintentar", "Volver a la selección", "No hay sonido porque\nfalta 3ds/dspfirm.cdc.\nEjecuta DSP1.",
		"No se encontró el archivo de sonido", "Formato de sonido no compatible\n(compatibles: ogg/mp3/wav/aiff/flac)", "Extremo (Ura)",
		"Cargando...", "No se encontraron canciones.\n\nPon los archivos TJA y de sonido\nen la carpeta tjafiles de la tarjeta SD.",
		"No se pudo cargar la partitura", "canciones", "START: Salir", "Aceptar", "Atrás", "Saltar 5", "Salir", "Básico", "Detalle", "Precisión",
		"Botones", "Pausa", "Margen de tiempo (s)", "Toca un botón para cambiar Don / Ka / Nada", "Buscar", "Parte del título o subtítulo",
		"No hay resultados", "Borrar búsqueda", "Vista previa", "Pantalla", "Título", "Barra de progreso", "Recuento",
		"Lo que se muestra al jugar", "Texto de notas", "Cerrar", "Dan-i Dojo", "APROBADO", "APROBADO ORO", "NO APROBADO", "Medidor de alma",
		"BIENes", "OKs", "MALes", "Puntuación", "Golpes de redoble", "Golpes", "Combo máximo", "Torre", "Canción", "Partitura", "Precisión",
		"ADLIB", "Bombas", "La partitura no tiene WAVE", "Comprobando canciones...", "Actualizando la lista...",
		"Lista de canciones actualizada", "¡COMBO COMPLETO!", "Cruceta / toque para girar  ¡Come las notas Ka!", "A / toque: otra vez",
		"B: volver a la selección", "Dan", "Canción %d / %d", "Animación de notas", "Puntuación", "Normal", "Shin-uchi", "Jugador", "Especial",
		"Entrenamiento", "Perfecto", "Invisible", "Oculto", "Linterna", "Contrarreloj", "Contrarreloj (difícil)", "Estricto", "Seguro",
		"Avalancha", "Buscaminas", "Ritmo dinámico", "Ajustado", "Práctica", "Compás", "Velocidad de la canción", "Marcador", "Rama", "Auto",
		"Normal", "Experto", "Maestro", "←→: compás  L/R: 5 compases  ↑↓: velocidad de la canción  X: marcador  Y: siguiente marcador",
		"Guía de ramas", "%d compases hasta la siguiente rama", "Sin condición de rama", "Calibrar desfase", "Golpea Don al ritmo del sonido",
		"Guardar", "Desfase %+d ms (%d golpes)", "Iniciar", "Sin reglas especiales", "Un MAL (incluidos los fallos)\nreinicia la canción",
		"Un MAL termina la canción\n(no superada)", "Oculta las notas\n(los nombres se ven)", "Oculta las notas y sus nombres",
		"Las notas se desvanecen\nal acercarse al círculo", "Solo se ve cerca del círculo\nLa luz se reduce con el combo",
		"La canción termina a los 25 s\nBIEN y OK añaden tiempo", "Como Contrarreloj, pero los golpes\nañaden menos tiempo",
		"OK cuenta como MAL", "OK cuenta como BIEN", "Cada nota se desplaza\na una velocidad aleatoria",
		"Algunas notas son bombas\nNo golpees las bombas",
		"Si tocas bien, la canción se acelera (hasta x2)\nLos fallos la devuelven a la normalidad", "Golpear donde no hay nota\ncuenta como MAL",
		"Pausa para elegir el compás a practicar\nCambia velocidad, marcadores y rama (sin récord)", "Abriendo el teclado…",
		"Cuenta al reanudar", "Efectos de sonido propios", "Guía de botones", "Canción Aleatoria", "Todas", "Sonidos propios cargados",
		"No hay sonidos propios", "Favoritos", "Añadida a favoritos", "Quitada de favoritos", "Personaje", "Bailarines", "Abajo", "Arriba",
		"Sonido del tambor", "Notas", "Fondo", "Cerrar", "Ordenar", "Por carpeta", "Título", "Subtítulo", "★ Mayor a menor", "★ Menor a mayor",
		"%s (notas grandes)", "Porcentaje de BIEN", "Golpes de redoble grande", "Golpes de globo", "Golpes de kusudama", ">= %s", "< %s",
		"<= %s", "= %s", "> %s", "!= %s", "fijada", "No hay más ramas",
	},
	{	// FR
		"ON", "OFF", "Facile", "Normal", "Difficile", "Extrême", "Auto", "Vitesse des notes", "x1", "x2", "x3", "x4", "Invisible", "Inversé",
		"Aléatoire", "25%", "50%", "Langue", "日本語", "English", "Español", "Taille du tampon", "Réinitialiser", "Afficher les FPS",
		"Attribution des boutons", "Score", "Combo max", "BON", "OK", "MAUVAIS", "Roulement", "Appuyez sur START", "Continuer", "Recommencer",
		"Retour à la sélection", "Pas de son car\n3ds/dspfirm.cdc est absent.\nLancez DSP1.", "Fichier audio introuvable",
		"Format audio non pris en charge\n(ogg/mp3/wav/aiff/flac acceptés)", "Extrême (Ura)", "Chargement...",
		"Aucune chanson trouvée.\n\nPlacez les fichiers TJA et audio\ndans le dossier tjafiles de la carte SD.",
		"Impossible de charger la partition", "chansons", "START : Quitter", "OK", "Retour", "Sauter 5", "Quitter", "Base", "Détails", "Timing",
		"Boutons", "Pause", "Fenêtre de timing (s)", "Touchez un bouton : Don / Ka / Aucun", "Rechercher", "Partie du titre ou du sous-titre",
		"Aucun résultat", "Effacer la recherche", "Aperçu musical", "Affichage", "Titre", "Barre de progression", "Jugements",
		"Affiché pendant la partie", "Texte des notes", "Fermer", "Dan-i Dojo", "RÉUSSI", "RÉUSSI OR", "ÉCHEC", "Jauge d'âme", "BON", "OK",
		"MAUVAIS", "Score", "Coups de roulement", "Coups", "Combo max", "Tour", "Chanson", "Partition", "Précision", "ADLIB", "Bombes",
		"La partition n'a pas de WAVE", "Vérification...", "Mise à jour de la liste...", "Liste des chansons mise à jour", "FULL COMBO !",
		"Croix / toucher pour tourner  Mangez les notes Ka !", "A / toucher : rejouer", "B : retour à la sélection", "Dan", "Chanson %d / %d",
		"Animation des notes", "Score", "Normal", "Shin-uchi", "Joueur", "Spécial", "Entraînement", "Parfait", "Invisible", "Caché",
		"Lampe torche", "Chrono", "Chrono (difficile)", "Strict", "Sûr", "Avalanche", "Démineur", "Rythme dynamique", "Serré", "Pratique",
		"Mesure", "Vitesse du morceau", "Signet", "Branche", "Auto", "Normal", "Expert", "Maître",
		"←→ : mesure  L/R : 5 mesures  ↑↓ : vitesse du morceau  X : signet  Y : signet suivant", "Guide des branches",
		"%d mesures avant la prochaine branche", "Pas de condition de branche", "Calibrer le décalage", "Frappez Don en rythme avec le son",
		"Enregistrer", "Décalage %+d ms (%d frappes)", "Démarrer", "Aucune règle spéciale", "Un MAUVAIS (ratés compris)\nrecommence la chanson",
		"Un MAUVAIS termine la chanson\n(échec)", "Cache les notes\n(les noms restent visibles)", "Cache les notes et leurs noms",
		"Les notes s'effacent\nen approchant du cercle", "On ne voit qu'autour du cercle\nLa lumière rétrécit avec le combo",
		"La chanson s'arrête après 25 s\nBIEN et OK ajoutent du temps", "Comme Chrono, mais les coups\najoutent moins de temps",
		"OK devient MAUVAIS", "OK devient BIEN", "Chaque note défile\nà une vitesse aléatoire",
		"Certaines notes sont des bombes\nNe frappez pas les bombes",
		"Bien jouer accélère la chanson (jusqu'à x2)\nLes erreurs la ramènent à la normale", "Frapper sans note\ncompte comme MAUVAIS",
		"Pause pour choisir la mesure à travailler\nVitesse, signets et branche modifiables (sans record)", "Ouverture du clavier…",
		"Compte à rebours", "Effets sonores perso", "Aide des touches", "Surprends-moi !", "Tous", "Sons perso chargés",
		"Aucun son perso trouvé", "Favoris", "Ajouté aux favoris", "Retiré des favoris", "Personnage", "Danseurs", "Bas", "Haut",
		"Son du tambour", "Notes", "Arrière-plan", "Fermer", "Trier", "Par dossier", "Titre", "Sous-titre", "★ Décroissant", "★ Croissant",
		"%s (grandes notes)", "Taux de BON", "Coups de grand roulement", "Coups de ballon", "Coups de kusudama", ">= %s", "< %s", "<= %s",
		"= %s", "> %s", "!= %s", "fixée", "Plus de branche",
	},
	{	// DE
		"ON", "OFF", "Einfach", "Normal", "Schwer", "Extrem", "Auto", "Notentempo", "x1", "x2", "x3", "x4", "Unsichtbar", "Umgekehrt", "Zufall",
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
		"Notenanimation", "Punktesystem", "Normal", "Shin-uchi", "Spieler", "Spezial", "Training", "Perfekt", "Unsichtbar", "Versteckt",
		"Taschenlampe", "Zeitlimit", "Zeitlimit (schwer)", "Streng", "Sicher", "Lawine", "Minensuche", "Dynamischer Beat", "Eng", "Übung",
		"Takt", "Songtempo", "Lesezeichen", "Zweig", "Auto", "Normal", "Experte", "Meister",
		"←→: Takt  L/R: 5 Takte  ↑↓: Songtempo  X: Lesezeichen  Y: nächstes Lesezeichen", "Zweig-Anzeige",
		"Noch %d Takte bis zum nächsten Zweig", "Keine Zweigbedingung", "Versatz kalibrieren", "Schlage Don im Takt des Tons", "Speichern",
		"Versatz %+d ms (%d Schläge)", "Starten", "Keine besonderen Regeln", "Ein SCHLECHT (auch verpasst)\nstartet den Song neu",
		"Ein SCHLECHT beendet den Song\n(nicht geschafft)", "Versteckt die Noten\n(Notennamen bleiben sichtbar)",
		"Versteckt Noten und Notennamen", "Noten verblassen kurz\nvor dem Trefferkreis",
		"Nur rund um den Trefferkreis sichtbar\nDas Licht schrumpft mit der Combo",
		"Der Song endet nach 25 Sekunden\nGUT und OK geben mehr Zeit", "Wie Zeitlimit, aber Treffer\ngeben weniger Zeit", "OK wird zu SCHLECHT",
		"OK wird zu GUT", "Jede Note scrollt\nmit zufälligem Tempo", "Einige Noten werden zu Bomben\nTriff die Bomben nicht",
		"Gutes Spiel beschleunigt den Song (bis x2)\nFehler bringen ihn zurück zum Normaltempo", "Schlagen ohne Note\nzählt als SCHLECHT",
		"Pause: Takt zum Üben wählen\nTempo, Lesezeichen und Zweig änderbar (keine Wertung)", "Tastatur wird geöffnet…",
		"Countdown beim Fortsetzen", "Eigene Soundeffekte", "Tastenhilfe", "Zufälliges Lied", "Alle", "Eigene Sounds geladen",
		"Keine eigenen Sounds gefunden", "Favoriten", "Zu Favoriten hinzugefügt", "Aus Favoriten entfernt", "Charakter", "Tänzer", "Unten",
		"Oben", "Trommelklang", "Noten", "Hintergrund", "Schließen", "Sortieren", "Nach Ordner", "Titel", "Untertitel", "★ Absteigend",
		"★ Aufsteigend", "%s (große Noten)", "GUT-Quote", "Schläge großer Wirbel", "Ballon-Schläge", "Kusudama-Schläge", ">= %s", "< %s",
		"<= %s", "= %s", "> %s", "!= %s", "fest", "Keine weiteren Zweige",
	},
	{	// IT
		"ON", "OFF", "Facile", "Normale", "Difficile", "Estremo", "Auto", "Velocità note", "x1", "x2", "x3", "x4", "Invisibile", "Invertito",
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
		"Giocatore", "Speciale", "Allenamento", "Perfetto", "Invisibile", "Nascosto", "Torcia", "A tempo", "A tempo (difficile)", "Rigoroso",
		"Sicuro", "Valanga", "Campo minato", "Ritmo dinamico", "Stretto", "Pratica", "Battuta", "Velocità del brano", "Segnalibro", "Ramo",
		"Auto", "Normale", "Esperto", "Maestro", "←→: battuta  L/R: 5 battute  ↑↓: velocità del brano  X: segnalibro  Y: segnalibro successivo",
		"Guida ai rami", "%d battute al prossimo ramo", "Nessuna condizione di ramo", "Calibra offset", "Colpisci Don a tempo con il suono",
		"Salva", "Offset %+d ms (%d colpi)", "Avvia", "Nessuna regola speciale", "Un MALE (anche mancato)\nricomincia la canzone",
		"Un MALE termina la canzone\n(fallita)", "Nasconde le note\n(i nomi restano visibili)", "Nasconde note e nomi",
		"Le note svaniscono\navvicinandosi al cerchio", "Si vede solo vicino al cerchio\nLa luce si riduce con la combo",
		"La canzone finisce dopo 25 s\nBENE e OK aggiungono tempo", "Come A tempo, ma i colpi\naggiungono meno tempo", "OK diventa MALE",
		"OK diventa BENE", "Ogni nota scorre\na velocità casuale", "Alcune note diventano bombe\nNon colpire le bombe",
		"Suonando bene la canzone accelera (fino a x2)\nGli errori la riportano normale", "Colpire senza nota\nconta come MALE",
		"Pausa per scegliere la battuta da provare\nVelocità, segnalibri e ramo modificabili (senza record)", "Apertura della tastiera…",
		"Conto alla ripresa", "Effetti sonori propri", "Guida tasti", "Brano casuale", "Tutti", "Suoni propri caricati",
		"Nessun suono proprio trovato", "Preferiti", "Aggiunto ai preferiti", "Rimosso dai preferiti", "Personaggio", "Ballerini", "Sotto",
		"Sopra", "Suono del tamburo", "Note", "Sfondo", "Chiudi", "Ordina", "Per cartella", "Titolo", "Sottotitolo", "★ Decrescente",
		"★ Crescente", "%s (note grandi)", "Percentuale di BUONO", "Colpi di rullata grande", "Colpi al palloncino", "Colpi al kusudama",
		">= %s", "< %s", "<= %s", "= %s", "> %s", "!= %s", "fisso", "Nessun altro ramo",
	},
	{	// PT
		"ON", "OFF", "Fácil", "Normal", "Difícil", "Extremo", "Auto", "Velocidade das notas", "x1", "x2", "x3", "x4", "Invisível", "Invertido",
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
		"Animação das notas", "Pontuação", "Normal", "Shin-uchi", "Jogador", "Especial", "Treino", "Perfeito", "Invisível", "Oculto", "Lanterna",
		"Cronometrado", "Cronometrado (difícil)", "Estrito", "Seguro", "Avalanche", "Campo minado", "Ritmo dinâmico", "Justo", "Prática",
		"Compasso", "Velocidade da música", "Marcador", "Ramo", "Auto", "Normal", "Experiente", "Mestre",
		"←→: compasso  L/R: 5 compassos  ↑↓: velocidade da música  X: marcador  Y: próximo marcador", "Guia de ramos",
		"%d compassos até o próximo ramo", "Sem condição de ramo", "Calibrar deslocamento", "Toque Don no ritmo do som", "Salvar",
		"Deslocamento %+d ms (%d toques)", "Iniciar", "Sem regras especiais", "Um RUIM (incluindo erros)\nreinicia a música",
		"Um RUIM termina a música\n(falhou)", "Esconde as notas\n(os nomes continuam visíveis)", "Esconde as notas e os nomes",
		"As notas somem\nao se aproximar do círculo", "Só se vê perto do círculo\nA luz diminui com o combo",
		"A música termina após 25 s\nBOM e OK dão mais tempo", "Como Cronometrado, mas os acertos\ndão menos tempo", "OK vira RUIM",
		"OK vira BOM", "Cada nota rola\nem velocidade aleatória", "Algumas notas viram bombas\nNão acerte as bombas",
		"Tocar bem acelera a música (até x2)\nErros a trazem de volta ao normal", "Bater onde não há nota\nconta como RUIM",
		"Pause para escolher o compasso a treinar\nMude velocidade, marcadores e ramo (sem recorde)", "Abrindo o teclado…",
		"Contagem ao retomar", "Efeitos sonoros próprios", "Guia de botões", "Música aleatória", "Todas", "Sons próprios carregados",
		"Nenhum som próprio encontrado", "Favoritos", "Adicionada aos favoritos", "Removida dos favoritos", "Personagem", "Dançarinos",
		"Embaixo", "Em cima", "Som do tambor", "Notas", "Fundo", "Fechar", "Ordenar", "Por pasta", "Título", "Subtítulo", "★ Maior a menor",
		"★ Menor a maior", "%s (notas grandes)", "Taxa de BOM", "Batidas do rufar grande", "Batidas no balão", "Batidas no kusudama", ">= %s",
		"< %s", "<= %s", "= %s", "> %s", "!= %s", "fixo", "Não há mais ramos",
	},
	{	// NL
		"ON", "OFF", "Makkelijk", "Normaal", "Moeilijk", "Extreem", "Auto", "Nootsnelheid", "x1", "x2", "x3", "x4", "Onzichtbaar", "Omgekeerd",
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
		"Notenanimatie", "Score", "Normaal", "Shin-uchi", "Speler", "Speciaal", "Training", "Perfect", "Onzichtbaar", "Verborgen", "Zaklamp",
		"Op tijd", "Op tijd (zwaar)", "Strikt", "Veilig", "Lawine", "Mijnenveger", "Dynamische beat", "Strak", "Oefenen", "Maat",
		"Nummersnelheid", "Bladwijzer", "Tak", "Auto", "Normaal", "Expert", "Meester",
		"←→: maat  L/R: 5 maten  ↑↓: nummersnelheid  X: bladwijzer  Y: volgende bladwijzer", "Takgids", "Nog %d maten tot de volgende tak",
		"Geen takvoorwaarde", "Offset kalibreren", "Sla Don in de maat van het geluid", "Opslaan", "Offset %+d ms (%d slagen)", "Starten",
		"Geen speciale regels", "Een SLECHT (ook gemist)\nstart het nummer opnieuw", "Een SLECHT beëindigt het nummer\n(mislukt)",
		"Verbergt de noten\n(namen blijven zichtbaar)", "Verbergt noten en namen", "Noten vervagen vlak\nvoor de cirkel",
		"Alleen rond de cirkel zichtbaar\nHet licht krimpt met je combo", "Het nummer stopt na 25 seconden\nGOED en OK geven extra tijd",
		"Zoals Op tijd, maar slagen\ngeven minder tijd", "OK wordt SLECHT", "OK wordt GOED", "Elke noot scrollt\nmet een willekeurige snelheid",
		"Sommige noten worden bommen\nSla de bommen niet", "Goed spelen versnelt het nummer (tot x2)\nFouten brengen het terug naar normaal",
		"Slaan zonder noot\ntelt als SLECHT", "Pauzeer om een maat te kiezen\nSnelheid, bladwijzers en tak instelbaar (geen score)",
		"Toetsenbord openen…", "Aftellen bij hervatten", "Eigen geluidseffecten", "Knoppenhulp", "Willekeurig Nummer", "Alle",
		"Eigen geluiden geladen", "Geen eigen geluiden gevonden", "Favorieten", "Toegevoegd aan favorieten", "Verwijderd uit favorieten",
		"Personage", "Dansers", "Onder", "Boven", "Trommelgeluid", "Noten", "Achtergrond", "Sluiten", "Sorteren", "Op map", "Titel",
		"Ondertitel", "★ Aflopend", "★ Oplopend", "%s (grote noten)", "GOED-percentage", "Slagen grote roffel", "Ballonslagen",
		"Kusudama-slagen", ">= %s", "< %s", "<= %s", "= %s", "> %s", "!= %s", "vast", "Geen takken meer",
	},
	{	// RU
		"ON", "OFF", "Легко", "Нормально", "Сложно", "Экстрим", "Авто", "Скорость нот", "x1", "x2", "x3", "x4", "Невидимые", "Наоборот",
		"Случайно", "25%", "50%", "Язык", "日本語", "English", "Español", "Размер буфера", "Сброс", "Показ FPS", "Назначение кнопок", "Очки",
		"Макс. комбо", "ХОРОШО", "НОРМ", "ПЛОХО", "Дробь", "Нажмите START", "Продолжить", "Заново", "К выбору песни",
		"Нет звука, так как\nотсутствует 3ds/dspfirm.cdc.\nЗапустите DSP1.", "Аудиофайл не найден",
		"Формат аудио не поддерживается\n(поддерживаются ogg/mp3/wav/aiff/flac)", "Экстрим (Ура)", "Загрузка...",
		"Песни не найдены.\n\nПоложите файлы TJA и аудио\nв папку tjafiles на SD-карте.", "Не удалось загрузить чарт", "песен", "START: Выход",
		"OK", "Назад", "Пропуск 5", "Выход", "Основное", "Детали", "Тайминг", "Кнопки", "Пауза", "Окно тайминга (с)",
		"Нажмите кнопку: Дон / Ка / Нет", "Поиск", "Часть названия или подзаголовка", "Ничего не найдено", "Сбросить поиск", "Превью песни",
		"Экран", "Название", "Полоса прогресса", "Счёт оценок", "Показывать во время игры", "Текст нот", "Закрыть", "Дан-и Додзё", "СДАНО",
		"СДАНО (ЗОЛОТО)", "НЕ СДАНО", "Шкала души", "ХОРОШО", "НОРМ", "ПЛОХО", "Очки", "Удары дроби", "Попадания", "Макс. комбо", "Башня",
		"Песня", "Чарт", "Точность", "ADLIB", "Бомбы", "В чарте нет WAVE", "Проверка песен...", "Обновление списка...", "Список песен обновлён",
		"ФУЛЛ КОМБО!", "Крестовина / касание — поворот  Ешьте ноты Ка!", "A / касание: ещё раз", "B: к выбору песни", "Дан", "Песня %d / %d",
		"Анимация нот", "Очки", "Обычные", "Шин-учи", "Игрок", "Особое", "Тренировка", "Идеально", "Невидимка", "Скрытые", "Фонарик", "На время",
		"На время (сложно)", "Строго", "Безопасно", "Лавина", "Сапёр", "Динамичный ритм", "Без промахов", "Практика", "Такт", "Скорость песни",
		"Закладка", "Ветка", "Авто", "Обычная", "Эксперт", "Мастер",
		"←→: такт  L/R: 5 тактов  ↑↓: скорость песни  X: закладка  Y: следующая закладка", "Подсказка ветвей", "До следующей ветки тактов: %d",
		"Нет условия ветвления", "Калибровка смещения", "Бейте Дон в такт звуку", "Сохранить", "Смещение %+d мс (ударов: %d)", "Начать",
		"Без особых правил", "ПЛОХО (и пропуск)\nначинает песню заново", "ПЛОХО завершает песню\n(провал)", "Скрывает ноты\n(названия видны)",
		"Скрывает ноты и названия", "Ноты исчезают\nу круга попадания", "Видно только около круга\nСвет сужается с ростом комбо",
		"Песня заканчивается через 25 с\nХОРОШО и НОРМ добавляют время", "Как «На время», но попадания\nдобавляют меньше времени",
		"НОРМ считается ПЛОХО", "НОРМ считается ХОРОШО", "Каждая нота летит\nсо случайной скоростью",
		"Часть нот становится бомбами\nНе бейте по бомбам", "Хорошая игра ускоряет песню (до x2)\nОшибки возвращают обычную скорость",
		"Удар без ноты\nсчитается ПЛОХО", "Пауза: выберите такт для тренировки\nСкорость, закладки и ветка (без рекорда)",
		"Открывается клавиатура…", "Отсчёт при продолжении", "Свои звуки", "Подсказки кнопок", "Случайная песня", "Все", "Загружены свои звуки",
		"Свои звуки не найдены", "Избранное", "Добавлено в избранное", "Удалено из избранного", "Персонаж", "Танцоры", "Снизу", "Сверху",
		"Звук барабана", "Ноты", "Фон", "Закрыть", "Сортировка", "По папкам", "Название", "Подзаголовок", "★ По убыванию", "★ По возрастанию",
		"%s (большие ноты)", "Доля ХОРОШО", "Удары большой дроби", "Удары по шару", "Удары по кусудаме", ">= %s", "< %s", "<= %s", "= %s",
		"> %s", "!= %s", "закреплено", "Веток больше нет",
	},
	{	// ZH
		"ON", "OFF", "简单", "普通", "困难", "魔王", "自动", "音符速度", "x1", "x2", "x3", "x4", "隐身", "反转", "随机", "25%", "50%", "语言", "日本語", "English",
		"Español", "缓冲区大小", "重置", "显示FPS", "按键设置", "分数", "最大连击", "良", "可", "不可", "连打", "按START返回", "继续演奏", "从头开始", "返回选曲",
		"由于缺少 3ds/dspfirm.cdc\n无法播放声音。\n请运行 DSP1。", "找不到音乐文件", "不支持的音乐文件格式\n(支持 ogg/mp3/wav/aiff/flac)", "魔王(里)", "加载中...",
		"找不到歌曲\n\n请将TJA文件和音乐文件\n放入SD卡的 tjafiles 文件夹", "无法读取谱面", "首", "START: 退出", "确定", "返回", "跳过5首", "退出", "基本", "详细", "判定", "按键", "暂停",
		"判定范围(秒)", "点击按键切换 咚/咔/无", "搜索", "输入曲名或副标题的一部分", "没有找到", "取消搜索", "选曲时播放", "显示", "曲名", "进度条", "判定数", "演奏画面中显示的内容", "音符文字", "关闭", "段位道场",
		"合格", "金合格", "不合格", "魂条", "良的数量", "可的数量", "不可的数量", "分数", "连打数", "击打数", "最大连击", "太鼓塔", "曲", "谱面", "精度", "即兴", "炸弹", "谱面中没有 WAVE",
		"正在检查歌曲列表…", "正在更新歌曲列表…", "歌曲列表已更新", "全连击!", "十字键 / 触摸改变方向  吃掉咔音符吧", "A / 触摸: 再玩一次", "B: 返回选曲", "段位", "第%d首 / %d", "音符动画", "配分", "普通",
		"真打", "玩家", "特殊", "特训", "完美", "隐身", "隐藏", "手电筒", "计时", "计时(困难)", "严格", "宽松", "雪崩", "扫雷", "动态节拍", "精准", "练习", "小节", "曲速", "书签", "分歧",
		"自动", "普通", "玄人", "达人", "←→: 小节  L/R: 5小节  ↑↓: 曲速  X: 书签  Y: 下一个书签", "分歧指引", "距下一个分歧 %d 小节", "无分歧条件", "偏移校准", "请配合声音敲击咚", "保存",
		"偏移 %+d ms(%d 次)", "开始", "没有特殊规则", "出现不可(包括漏打)\n就从头重来", "出现不可时演奏结束\n(未通过)", "隐藏音符\n(咚・咔的文字会显示)", "隐藏音符和文字", "音符接近判定框时\n会逐渐消失",
		"只能看见判定框周围\n连击越多可见范围越小", "25秒后演奏结束\n打出良・可可以延长时间", "与计时相同\n但时间更难延长", "可会变成不可", "可会变成良", "每个音符的流动速度\n都不相同", "部分音符会变成炸弹\n请不要敲炸弹",
		"打得好曲子会变快(最多2倍)\n失误会慢慢恢复原速", "在没有音符的地方敲击\n会算作不可", "暂停时可选择小节练习\n可改变曲速・书签・分歧(不记录成绩)", "正在打开键盘…", "继续时倒数", "替换音效", "按键说明", "随机歌曲", "全部",
		"已替换的音效", "没有可替换的音效", "收藏", "已加入收藏", "已取消收藏", "角色", "舞者", "下方", "上方", "鼓声音色", "音符", "背景", "关闭", "排序", "文件夹顺序", "曲名", "副标题", "★从高到低",
		"★从低到高", "大音符的%s", "良的比例", "大连打的打数", "气球的打数", "彩球的打数", "%s以上", "未满%s", "%s以下", "正好%s", "大于%s", "%s以外", "固定", "之后没有分歧",
	},
	{	// TW
		"ON", "OFF", "簡單", "普通", "困難", "魔王", "自動", "音符速度", "x1", "x2", "x3", "x4", "隱身", "反轉", "隨機", "25%", "50%", "語言", "日本語", "English",
		"Español", "緩衝區大小", "重設", "顯示FPS", "按鍵設定", "分數", "最大連段", "良", "可", "不可", "連打", "按START返回", "繼續演奏", "從頭開始", "返回選曲",
		"由於缺少 3ds/dspfirm.cdc\n無法播放聲音。\n請執行 DSP1。", "找不到音樂檔案", "不支援的音樂檔案格式\n(支援 ogg/mp3/wav/aiff/flac)", "魔王(裏)", "讀取中...",
		"找不到歌曲\n\n請將TJA檔案和音樂檔案\n放入SD卡的 tjafiles 資料夾", "無法讀取譜面", "首", "START: 結束", "確定", "返回", "跳5首", "結束", "基本", "詳細", "判定", "按鍵", "暫停",
		"判定範圍(秒)", "點擊按鍵切換 咚/咔/無", "搜尋", "輸入曲名或副標題的一部分", "沒有找到", "取消搜尋", "選曲時播放", "顯示", "曲名", "進度條", "判定數", "演奏畫面中顯示的內容", "音符文字", "關閉", "段位道場",
		"合格", "金合格", "不合格", "魂槽", "良的數量", "可的數量", "不可的數量", "分數", "連打數", "擊打數", "最大連段", "太鼓塔", "曲", "譜面", "精度", "即興", "炸彈", "譜面中沒有 WAVE",
		"正在檢查歌曲列表…", "正在更新歌曲列表…", "歌曲列表已更新", "全連段!", "十字鍵 / 觸控改變方向  吃掉咔音符吧", "A / 觸控: 再玩一次", "B: 返回選曲", "段位", "第%d首 / %d", "音符動畫", "配分", "普通",
		"真打", "玩家", "特殊", "特訓", "完美", "隱身", "隱藏", "手電筒", "計時", "計時(困難)", "嚴格", "寬鬆", "雪崩", "踩地雷", "動態節拍", "精準", "練習", "小節", "曲速", "書籤", "分歧",
		"自動", "普通", "玄人", "達人", "←→: 小節  L/R: 5小節  ↑↓: 曲速  X: 書籤  Y: 下一個書籤", "分歧指引", "距下一個分歧 %d 小節", "無分歧條件", "偏移校準", "請配合聲音敲擊咚", "儲存",
		"偏移 %+d ms(%d 次)", "開始", "沒有特殊規則", "出現不可(包括漏打)\n就從頭重來", "出現不可時演奏結束\n(未通過)", "隱藏音符\n(咚・咔的文字會顯示)", "隱藏音符和文字", "音符接近判定框時\n會逐漸消失",
		"只能看見判定框周圍\n連擊越多可見範圍越小", "25秒後演奏結束\n打出良・可可以延長時間", "與計時相同\n但時間更難延長", "可會變成不可", "可會變成良", "每個音符的流動速度\n都不相同", "部分音符會變成炸彈\n請不要敲炸彈",
		"打得好曲子會變快(最多2倍)\n失誤會慢慢恢復原速", "在沒有音符的地方敲擊\n會算作不可", "暫停時可選擇小節練習\n可改變曲速・書籤・分歧(不記錄成績)", "正在開啟鍵盤…", "繼續時倒數", "替換音效", "按鍵說明", "隨機歌曲", "全部",
		"已替換的音效", "沒有可替換的音效", "收藏", "已加入收藏", "已取消收藏", "角色", "舞者", "下方", "上方", "鼓聲音色", "音符", "背景", "關閉", "排序", "資料夾順序", "曲名", "副標題", "★由高到低",
		"★由低到高", "大音符的%s", "良的比例", "大連打的打數", "氣球的打數", "彩球的打數", "%s以上", "未滿%s", "%s以下", "正好%s", "大於%s", "%s以外", "固定", "之後沒有分歧",
	},
	{	// KO
		"ON", "OFF", "쉬움", "보통", "어려움", "귀신", "자동", "노트 속도", "x1", "x2", "x3", "x4", "스텔스", "반대로", "랜덤", "25%", "50%", "언어", "日本語", "English",
		"Español", "버퍼 크기", "초기화", "FPS 표시", "버튼 설정", "점수", "최대 콤보", "얼쑤", "좋다", "에구", "연타", "START를 눌러 돌아가기", "계속하기", "처음부터 다시", "곡 선택으로",
		"3ds/dspfirm.cdc가 없어서\n소리가 나지 않습니다.\nDSP1을 실행해 주세요.", "음악 파일을 찾을 수 없습니다", "지원하지 않는 음악 파일 형식입니다\n(ogg/mp3/wav/aiff/flac 지원)", "귀신(뒤)",
		"로딩 중...", "곡을 찾을 수 없습니다\n\nSD 카드의 tjafiles 폴더에\nTJA 파일과 음악 파일을 넣어 주세요", "채보를 읽을 수 없습니다", "곡", "START: 종료", "결정", "뒤로", "5곡 이동", "종료",
		"기본", "상세", "판정", "버튼", "일시정지", "판정 범위(초)", "버튼을 터치해서 쿵/딱/없음 전환", "검색", "곡명·부제목의 일부를 입력", "찾지 못했습니다", "검색 해제", "곡 미리 듣기", "표시", "곡명",
		"진행 바", "판정 수", "연주 화면에 표시할 항목", "노트 문자", "닫기", "단위도장", "합격", "금합격", "불합격", "혼 게이지", "얼쑤 수", "좋다 수", "에구 수", "점수", "연타 수", "친 수",
		"최대 콤보", "타워", "곡", "채보", "정확도", "애드리브", "폭탄", "채보에 WAVE가 없습니다", "곡 목록 확인 중…", "곡 목록 업데이트 중…", "곡 목록을 업데이트했습니다", "풀 콤보!",
		"십자 버튼 / 터치로 방향 전환  딱 노트를 먹자", "A / 터치: 다시 하기", "B: 곡 선택으로", "단위", "%d번째 곡 / %d", "음표 애니메이션", "점수 방식", "일반", "신우치", "플레이어", "특수", "특훈",
		"완벽", "투명", "히든", "플래시라이트", "타이머", "타이머(매운맛)", "엄격", "무난", "눈사태", "지뢰찾기", "다이내믹 비트", "타이트", "연습", "마디", "곡 속도", "책갈피", "분기", "자동", "보통",
		"현인", "달인", "←→: 마디  L/R: 5마디  ↑↓: 곡 속도  X: 책갈피  Y: 다음 책갈피", "분기 가이드", "다음 분기까지 %d마디", "분기 조건 없음", "오프셋 조정", "소리에 맞춰 쿵을 치세요", "저장",
		"오프셋 %+d ms (%d회)", "시작", "특별한 규칙 없음", "에구(놓침 포함)가 나오면\n처음부터 다시 시작", "에구가 나오면 연주 종료\n(클리어 실패)", "음표를 숨김\n(쿵・딱 글자는 표시)", "음표와 글자를 숨김",
		"음표가 판정 원에 가까워지면\n사라져 갑니다", "판정 원 주변만 보입니다\n콤보가 늘면 보이는 범위가 좁아집니다", "25초가 지나면 연주 종료\n얼쑤・좋다로 시간이 늘어납니다", "타이머와 같지만\n시간이 잘 늘지 않습니다",
		"좋다가 에구가 됩니다", "좋다가 얼쑤가 됩니다", "음표마다 흐르는 속도가\n제각각이 됩니다", "일부 음표가 폭탄이 됩니다\n폭탄은 치지 마세요", "잘 치면 곡이 빨라집니다(최대 2배)\n실수하면 원래 속도로 돌아갑니다",
		"음표가 없는 곳을 치면\n에구가 됩니다", "일시정지에서 마디를 골라 연습\n곡 속도・책갈피・분기 변경 가능(기록 없음)", "키보드를 여는 중…", "재개 시 카운트", "효과음 교체", "버튼 안내", "랜덤 곡", "전체",
		"교체한 효과음", "교체할 효과음이 없습니다", "즐겨찾기", "즐겨찾기에 추가했습니다", "즐겨찾기에서 삭제했습니다", "캐릭터", "댄서", "아래", "위", "북 음색", "음표", "배경", "닫기", "정렬", "폴더 순",
		"곡명 순", "부제목 순", "★ 높은 순", "★ 낮은 순", "큰 음표 %s", "얼쑤 비율", "큰 연타 수", "풍선 타수", "박 타수", "%s 이상", "%s 미만", "%s 이하", "정확히 %s", "%s 초과",
		"%s 이외", "고정", "이후 분기 없음",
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
	g_opt.swap = false;
	g_opt.disp_fps = false;
	g_opt.preview = true;
	g_opt.resume_count = true;
	g_opt.exse = false;
	g_opt.disp_key_guide = true;
	g_opt.song_speed = 1.0;
	g_opt.disp_title = true;
	g_opt.title_top = false;
	g_opt.disp_progress = true;
	g_opt.progress_top = false;
	g_opt.disp_judge_count = true;
	g_opt.judge_top = false;
	g_opt.disp_senote = true;
	g_opt.note_anim = true;
	g_opt.disp_don = true;
	g_opt.char_skin = "romfs:";
	g_opt.disp_dancer = true;
	g_opt.dancer_skin = "romfs:";
	g_opt.char_random = g_opt.dancer_random = false;
	g_opt.char_pool.clear();
	g_opt.dancer_pool.clear();
	g_opt.tone_on = g_opt.tone_random = false;
	g_opt.tone.clear();
	g_opt.tone_pool.clear();
	g_opt.note_on = g_opt.note_random = g_opt.bg_on = g_opt.bg_random = false;
	g_opt.note_skin.clear(); g_opt.bg_skin.clear();
	g_opt.note_pool.clear(); g_opt.bg_pool.clear();
	g_opt.shinuchi = false;
	g_opt.player = 1;
	g_opt.special = 0;
	g_opt.practice = false;
	g_opt.branch_guide = false;
	g_opt.song_sort = SORT_FOLDER;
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
static void json_get_strings(json_t* root, const char* key, std::vector<std::string>& out) {
	json_t* a = json_object_get(root, key);
	if (!json_is_array(a)) return;
	out.clear();
	for (size_t i = 0; i < json_array_size(a); i++) if (json_is_string(json_array_get(a, i))) out.push_back(json_string_value(json_array_get(a, i)));
}

static bool json_get_bool(json_t* root, const char* key, bool def) {
	json_t* v = json_object_get(root, key);
	if (json_is_boolean(v)) return json_is_true(v);
	if (json_is_integer(v)) return json_integer_value(v) != 0;	// 手で 0 / 1 と書いた時
	return def;
}

void option_load() {

	option_init_default();

	std::string raw;
	json_t* root = read_whole_file(SETTING_FILE, raw, 1024 * 1024) ? json_parse_safe(raw) : NULL;
	if (root != NULL && !json_is_object(root)) { json_decref(root); root = NULL; }
	if (root == NULL && file_exists(SETTING_FILE)) keep_backup(SETTING_FILE);	// 書き換えに失敗した設定を、初期値で上書きしてなくさない
	// 設定ファイルが無い(初めての起動)か言語が書かれていなければ、本体の言語にする
	const int lang = root ? json_get_int(root, "lang", -1) : -1;
	g_opt.lang = lang >= 0 && lang < LANG_NUM ? lang : system_lang();
	if (root != NULL) {

		g_opt.buffer_size = json_get_int(root, "buffer_size", g_opt.buffer_size);
		g_opt.autoplay = json_get_bool(root, "isAuto", g_opt.autoplay);
		g_opt.swap = json_get_bool(root, "isSwap", g_opt.swap);
		g_opt.disp_fps = json_get_bool(root, "dispFps", g_opt.disp_fps);
		g_opt.preview = json_get_bool(root, "preview", g_opt.preview);
		g_opt.resume_count = json_get_bool(root, "resumeCount", g_opt.resume_count);
		g_opt.exse = json_get_bool(root, "exse", g_opt.exse);
		g_opt.disp_key_guide = json_get_bool(root, "dispKeyGuide", g_opt.disp_key_guide);
		g_opt.song_speed = json_get_real(root, "songSpeed", g_opt.song_speed);
		if (!(g_opt.song_speed >= 0.5 && g_opt.song_speed <= SONG_SPEED_MAX)) g_opt.song_speed = 1.0;
		g_opt.disp_title = json_get_bool(root, "dispTitle", g_opt.disp_title);
		g_opt.disp_progress = json_get_bool(root, "dispProgress", g_opt.disp_progress);
		g_opt.title_top = json_get_bool(root, "titleTop", g_opt.title_top);
		g_opt.progress_top = json_get_bool(root, "progressTop", g_opt.progress_top);
		g_opt.disp_judge_count = json_get_bool(root, "dispJudgeCount", g_opt.disp_judge_count);
		g_opt.judge_top = json_get_bool(root, "judgeTop", g_opt.judge_top);
		g_opt.branch_guide = json_get_bool(root, "branchGuide", g_opt.branch_guide);
		g_opt.disp_senote = json_get_bool(root, "dispSENote", g_opt.disp_senote);
		g_opt.note_anim = json_get_bool(root, "noteAnim", g_opt.note_anim);
		g_opt.disp_don = json_get_bool(root, "dispDon", g_opt.disp_don);
		g_opt.char_skin = json_get_string(root, "charSkin", g_opt.char_skin);
		g_opt.disp_dancer = json_get_bool(root, "dispDancer", g_opt.disp_dancer);
		g_opt.dancer_skin = json_get_string(root, "dancerSkin", g_opt.dancer_skin);
		g_opt.char_random = json_get_bool(root, "charRandom", g_opt.char_random);
		g_opt.dancer_random = json_get_bool(root, "dancerRandom", g_opt.dancer_random);
		json_get_strings(root, "charPool", g_opt.char_pool);
		json_get_strings(root, "dancerPool", g_opt.dancer_pool);
		g_opt.tone_on = json_get_bool(root, "toneOn", g_opt.tone_on);
		g_opt.tone = json_get_string(root, "tone", g_opt.tone);
		g_opt.tone_random = json_get_bool(root, "toneRandom", g_opt.tone_random);
		json_get_strings(root, "tonePool", g_opt.tone_pool);
		g_opt.note_on = json_get_bool(root, "noteOn", g_opt.note_on);
		g_opt.note_skin = json_get_string(root, "noteSkin", g_opt.note_skin);
		g_opt.note_random = json_get_bool(root, "noteRandom", g_opt.note_random);
		json_get_strings(root, "notePool", g_opt.note_pool);
		g_opt.bg_on = json_get_bool(root, "bgOn", g_opt.bg_on);
		g_opt.bg_skin = json_get_string(root, "bgSkin", g_opt.bg_skin);
		g_opt.bg_random = json_get_bool(root, "bgRandom", g_opt.bg_random);
		json_get_strings(root, "bgPool", g_opt.bg_pool);
		g_opt.shinuchi = json_get_bool(root, "shinuchi", g_opt.shinuchi);
		g_opt.player = json_get_bool(root, "player2", g_opt.player == 2) ? 2 : 1;
		if (json_object_get(root, "specialMask")) g_opt.special = special_sanitize((unsigned)json_get_int(root, "specialMask", 0));
		else {	// 前の版は 1 つだけ("special" の番号)
			int n = json_get_int(root, "special", 0);
			g_opt.special = n > 0 && n < SPECIAL_NUM ? SPECIAL_BIT(n) : 0;
			// さらに前の版の「ステルス」(isStelth)は、とくしゅの「ステルス」にする
			if (!json_object_get(root, "special") && json_get_bool(root, "isStelth", false)) g_opt.special = SPECIAL_BIT(SPECIAL_STEALTH);
		}
		// れんしゅうは別の項目にした(前の版でとくしゅの中で選んでいた時は、こちらを ON にする)
		g_opt.practice = json_get_bool(root, "practice", (g_opt.special & SPECIAL_BIT(SPECIAL_PRACTICE)) != 0);
		g_opt.special &= ~SPECIAL_BIT(SPECIAL_PRACTICE);
		g_opt.song_sort = json_get_int(root, "songSort", g_opt.song_sort);
		if (g_opt.song_sort < 0 || g_opt.song_sort >= SORT_NUM) g_opt.song_sort = SORT_FOLDER;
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

	if (a.lang != b.lang || a.buffer_size != b.buffer_size || a.autoplay != b.autoplay ||
		a.swap != b.swap || a.disp_fps != b.disp_fps || a.preview != b.preview || a.resume_count != b.resume_count || a.exse != b.exse || a.disp_key_guide != b.disp_key_guide || a.practice != b.practice || a.song_speed != b.song_speed || a.disp_title != b.disp_title || a.disp_progress != b.disp_progress || a.title_top != b.title_top || a.progress_top != b.progress_top || a.disp_judge_count != b.disp_judge_count || a.judge_top != b.judge_top || a.branch_guide != b.branch_guide || a.disp_senote != b.disp_senote || a.note_anim != b.note_anim || a.disp_don != b.disp_don || a.char_skin != b.char_skin || a.disp_dancer != b.disp_dancer || a.dancer_skin != b.dancer_skin || a.char_random != b.char_random || a.dancer_random != b.dancer_random || a.char_pool != b.char_pool || a.dancer_pool != b.dancer_pool || a.tone_on != b.tone_on || a.tone != b.tone || a.tone_random != b.tone_random || a.tone_pool != b.tone_pool ||
		a.note_on != b.note_on || a.note_skin != b.note_skin || a.note_random != b.note_random || a.note_pool != b.note_pool || a.bg_on != b.bg_on || a.bg_skin != b.bg_skin || a.bg_random != b.bg_random || a.bg_pool != b.bg_pool || a.shinuchi != b.shinuchi || a.player != b.player || a.special != b.special || a.last_song != b.last_song || a.song_sort != b.song_sort || a.random != b.random || a.speed != b.speed ||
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
	json_object_set_new(root, "isStelth", json_boolean((g_opt.special & SPECIAL_BIT(SPECIAL_STEALTH)) != 0));
	json_object_set_new(root, "isSwap", json_boolean(g_opt.swap));
	json_object_set_new(root, "dispFps", json_boolean(g_opt.disp_fps));
	json_object_set_new(root, "preview", json_boolean(g_opt.preview));
	json_object_set_new(root, "resumeCount", json_boolean(g_opt.resume_count));
	json_object_set_new(root, "exse", json_boolean(g_opt.exse));
	json_object_set_new(root, "dispKeyGuide", json_boolean(g_opt.disp_key_guide));
	json_object_set_new(root, "songSpeed", json_real(g_opt.song_speed));
	json_object_set_new(root, "dispTitle", json_boolean(g_opt.disp_title));
	json_object_set_new(root, "dispProgress", json_boolean(g_opt.disp_progress));
	json_object_set_new(root, "titleTop", json_boolean(g_opt.title_top));
	json_object_set_new(root, "progressTop", json_boolean(g_opt.progress_top));
	json_object_set_new(root, "dispJudgeCount", json_boolean(g_opt.disp_judge_count));
	json_object_set_new(root, "judgeTop", json_boolean(g_opt.judge_top));
	json_object_set_new(root, "branchGuide", json_boolean(g_opt.branch_guide));
	json_object_set_new(root, "dispSENote", json_boolean(g_opt.disp_senote));
	json_object_set_new(root, "noteAnim", json_boolean(g_opt.note_anim));
	json_object_set_new(root, "dispDon", json_boolean(g_opt.disp_don));
	json_object_set_new(root, "charSkin", json_string(g_opt.char_skin.c_str()));
	json_object_set_new(root, "dispDancer", json_boolean(g_opt.disp_dancer));
	json_object_set_new(root, "dancerSkin", json_string(g_opt.dancer_skin.c_str()));
	json_object_set_new(root, "charRandom", json_boolean(g_opt.char_random));
	json_object_set_new(root, "dancerRandom", json_boolean(g_opt.dancer_random));
	json_object_set_new(root, "toneOn", json_boolean(g_opt.tone_on));
	json_object_set_new(root, "tone", json_string(g_opt.tone.c_str()));
	json_object_set_new(root, "toneRandom", json_boolean(g_opt.tone_random));
	json_object_set_new(root, "noteOn", json_boolean(g_opt.note_on));
	json_object_set_new(root, "noteSkin", json_string(g_opt.note_skin.c_str()));
	json_object_set_new(root, "noteRandom", json_boolean(g_opt.note_random));
	json_object_set_new(root, "bgOn", json_boolean(g_opt.bg_on));
	json_object_set_new(root, "bgSkin", json_string(g_opt.bg_skin.c_str()));
	json_object_set_new(root, "bgRandom", json_boolean(g_opt.bg_random));
	const struct { const char* key; const std::vector<std::string>* pool; } pools[] = {
		{ "charPool", &g_opt.char_pool }, { "dancerPool", &g_opt.dancer_pool }, { "tonePool", &g_opt.tone_pool }, { "notePool", &g_opt.note_pool }, { "bgPool", &g_opt.bg_pool },
	};
	for (const auto& k : pools) {
		json_t* arr = json_array();
		for (const std::string& s : *k.pool) json_array_append_new(arr, json_string(s.c_str()));
		json_object_set_new(root, k.key, arr);
	}
	json_object_set_new(root, "shinuchi", json_boolean(g_opt.shinuchi));
	json_object_set_new(root, "player2", json_boolean(g_opt.player == 2));
	json_object_set_new(root, "specialMask", json_integer(g_opt.special));
	json_object_set_new(root, "practice", json_boolean(g_opt.practice));
	{	// 前の版のために、いちばん小さい番号も "special" に書く
		int n = 0;
		for (int m = 1; m < SPECIAL_NUM; m++) if (g_opt.special & SPECIAL_BIT(m)) { n = m; break; }
		json_object_set_new(root, "special", json_integer(n));
	}
	json_object_set_new(root, "songSort", json_integer(g_opt.song_sort));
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
#define CTRL_W    184.0f
// 右のスクロールバー(全ページに出すが、動くのは項目が画面に入りきらないページだけ)
#define SB_X      302.0f
#define SB_W      14.0f
#define SB_BTN_H  16.0f
#define SB_TOP    (TAB_H + 4)
#define SB_BOTTOM (BOTTOM_HEIGHT - 4.0f)
#define DETAIL_ROWS 15
static float g_row_off = 0;		// 項目のスクロール量(今のページ)
static float g_detail_scroll = 0;	// 詳細タブのスクロール量
static float g_disp_scroll = 0;		// 表示タブのスクロール量
static bool g_sb_drag = false;		// スクロールバーをドラッグ中

// hint: 入力欄が空の時に薄く出す説明(項目名と範囲)。init: 最初から入れておく今の値
static bool input_number(int max_digits, bool dot, bool minus, const char* hint, const char* init, double* out) {

	SwkbdState swkbd;
	char buf[32];
	memset(buf, 0, sizeof(buf));
	swkbdInit(&swkbd, SWKBD_TYPE_NUMPAD, 2, max_digits);
	swkbdSetValidation(&swkbd, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	swkbdSetFeatures(&swkbd, SWKBD_FIXED_WIDTH);
	if (hint) swkbdSetHintText(&swkbd, hint);
	if (init) swkbdSetInitialText(&swkbd, init);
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
enum NUM_FIELD { NF_NONE = -1, NF_BUFFER, NF_SPEED, NF_SONG_SPEED, NF_OFFSET, NF_JUDGE0, NF_JUDGE1, NF_JUDGE2 };
static int g_num_req = NF_NONE;
static bool g_calib_req = false;
bool option_input_pending() { return g_num_req != NF_NONE; }
bool option_calib_requested() { bool r = g_calib_req; g_calib_req = false; return r; }

std::string song_speed_text(double v) {
	char b[32];
	snprintf(b, sizeof(b), "x%.3f", v);
	std::string s = b;
	for (int i = 0; i < 2 && s.back() == '0'; i++) s.pop_back();
	return s;
}

bool option_handle_input() {

	if (g_num_req == NF_NONE) return false;
	int f = g_num_req;
	g_num_req = NF_NONE;
	select_preview_stop();		// キーボード表示中は選曲画面の曲を止める
	double v;
	char hint[96], init[32];
	switch (f) {
	case NF_BUFFER:
		snprintf(hint, sizeof(hint), "%s (%d - %d)", tr(TEXT_BUFFERSIZE), MIN_BUFFER_SIZE, MAX_BUFFER_SIZE);
		snprintf(init, sizeof(init), "%d", g_opt.buffer_size);
		if (input_number(6, false, false, hint, init, &v)) {
			int b = (int)v;
			if (b < MIN_BUFFER_SIZE) b = MIN_BUFFER_SIZE;
			if (b > MAX_BUFFER_SIZE) b = MAX_BUFFER_SIZE;
			g_opt.buffer_size = b;
		}
		break;
	case NF_SPEED:
		snprintf(hint, sizeof(hint), "%s (0.5 - 10)", tr(TEXT_SPEED));
		snprintf(init, sizeof(init), "%g", g_opt.speed);
		if (input_number(5, true, false, hint, init, &v)) {
			if (v > 10.0) v = 10.0;
			if (v < 0.5) v = 0.5;
			g_opt.speed = v;
		}
		break;
	case NF_SONG_SPEED:	// 小数第三位まで
		snprintf(hint, sizeof(hint), "%s (0.5 - 3)", tr(TEXT_PR_SONG_SPEED));
		snprintf(init, sizeof(init), "%g", g_opt.song_speed);
		if (input_number(5, true, false, hint, init, &v)) {
			v = floor(v * 1000 + 0.5) / 1000;
			if (v > SONG_SPEED_MAX) v = SONG_SPEED_MAX;
			if (v < 0.5) v = 0.5;
			g_opt.song_speed = v;
			music_set_speed((float)v);	// 流れている試聴にもすぐ反映
		}
		break;
	case NF_OFFSET:
		snprintf(hint, sizeof(hint), "offset (-10 - 10)");
		snprintf(init, sizeof(init), "%g", g_opt.offset);
		if (input_number(6, true, true, hint, init, &v)) {
			if (v > 10.0) v = 10.0;
			if (v < -10.0) v = -10.0;
			g_opt.offset = v;
		}
		break;
	case NF_JUDGE0:
	case NF_JUDGE1:
	case NF_JUDGE2: {
		double* ranges[3] = { &g_opt.judge_perfect, &g_opt.judge_nice, &g_opt.judge_bad };
		const int labels[3] = { TEXT_PERFECT, TEXT_NICE, TEXT_BAD };
		snprintf(hint, sizeof(hint), "%s (0 - 1)", tr(labels[f - NF_JUDGE0]));
		snprintf(init, sizeof(init), "%g", *ranges[f - NF_JUDGE0]);
		if (input_number(5, true, false, hint, init, &v) && v > 0 && v < 1.0) {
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

// タッチした所が当たっていれば true。設定を触った音(カチッ)を鳴らす
static bool hit_click(const touchPosition& tp, float x, float y, float w, float h) {
	if (!hit_rect(tp, x, y, w, h)) return false;
	se_play(SOUND_CLICK);
	return true;
}

static void cycle_keymap(int* v) {
	*v = (*v == KEYMAP_DON) ? KEYMAP_KATSU : (*v == KEYMAP_KATSU) ? KEYMAP_NONE : KEYMAP_DON;
}

// ボタン割り当て(ドン/カツ)の丸ボタン。タッチで切り替え
static void keymap_button(float x, float y, const char* label, int id, const touchPosition& tp, u32 kDown) {

	int v = g_opt.keymap[id];
	float cx = x + 8, cy = y + 10;
	if (v == KEYMAP_DON || v == KEYMAP_KATSU) {	// 演奏と同じ音符の画像
		draw_sprite_ex(v == KEYMAP_DON ? SPRITE_DON : SPRITE_KATSU, cx, cy, 1.0f, 0.55f);	// 半透明(ボタン名が読みやすいように)
		if (label) {	// 音符の上でも読めるよう、黒い縁を付ける
			for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++)
				if (dx || dy) draw_text(cx + dx, cy - 7 + dy, 0.45f, 0x000000, label, ALIGN_CENTER);
			draw_text(cx, cy - 7, 0.45f, UI_TEXT, label, ALIGN_CENTER);
		}
	}
	else {
		draw_circle(cx, cy, 12, 0xFFFFFF, 0.9f);
		draw_circle(cx, cy, 10.5f, UI_PANEL_HI);
		if (label) draw_text(cx, cy - 7, 0.45f, UI_TEXT, label, ALIGN_CENTER);
	}
	if ((kDown & KEY_TOUCH) && hit_click(tp, cx - 13, cy - 13, 26, 26)) cycle_keymap(&g_opt.keymap[id]);
}

// ラベル + セグメント切り替え。タッチされた項目の番号を返す(なければ -1)
static int row_choices(int row, const char* label, const char** names, const bool* on, int n,
	const touchPosition& tp, u32 kDown) {

	float y = ROW_Y0 + ROW_STEP * row - g_row_off;
	draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, label, CTRL_X - 16);
	draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
	float sw = CTRL_W / n;
	int touched = -1;
	for (int i = 0; i < n; i++) {
		float x = CTRL_X + sw * i;
		if (on[i]) draw_round_rect(x + 2, y + 2, sw - 4, 20, 10, UI_ACCENT);
		draw_text_fit(x + sw / 2, y + 5, 0.45f, on[i] ? UI_TEXT : UI_TEXT_SUB, names[i], sw - 8, ALIGN_CENTER);
		if ((kDown & KEY_TOUCH) && hit_click(tp, x, y - 3, sw, 30)) touched = i;
	}
	return touched;
}

// ラベル + 値(タッチで入力) + リセット
static void row_value(int row, const char* label, const char* value, bool* touch_value, bool* touch_reset,
	const touchPosition& tp, u32 kDown) {

	float y = ROW_Y0 + ROW_STEP * row - g_row_off;
	draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, label, CTRL_X - 16);
	const float vw = 124;
	draw_round_rect(CTRL_X, y, vw, 24, 12, UI_PANEL);
	draw_text(CTRL_X + vw / 2, y + 4, 0.5f, UI_TEXT, value, ALIGN_CENTER);
	*touch_value = (kDown & KEY_TOUCH) && hit_click(tp, CTRL_X, y - 3, vw, 30);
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
static bool g_sort_menu = false;	// 並べ替えの一覧を開いている
static int g_skin_menu = 0;		// スキンの一覧を開いている(SK_CHAR など)

static bool g_special_menu = false;	// とくしゅの一覧を開いている
static int g_special_desc = -1;		// 一覧の下に説明を出している項目(-1 = 選んでいる中のはじめのもの)

int special_group(int m) {
	switch (m) {
	case SPECIAL_TOKKUN: case SPECIAL_KANPEKI: return 0;	// 不可を出した時
	case SPECIAL_TIMED: case SPECIAL_TIMED_HARD: return 1;	// タイマー
	case SPECIAL_DORON: case SPECIAL_STEALTH: case SPECIAL_HIDDEN: case SPECIAL_FLASHLIGHT: return 2;	// 見え方
	case SPECIAL_JUST: case SPECIAL_SAFE: return 3;			// 判定
	default: return -1;
	}
}
unsigned special_toggle(unsigned mask, int m) {
	if (m <= SPECIAL_NONE || m >= SPECIAL_NUM) return 0;
	if (mask & SPECIAL_BIT(m)) return mask & ~SPECIAL_BIT(m);
	int g = special_group(m);
	if (g >= 0) for (int k = 1; k < SPECIAL_NUM; k++) if (k != m && special_group(k) == g) mask &= ~SPECIAL_BIT(k);
	return mask | SPECIAL_BIT(m);
}
unsigned special_sanitize(unsigned mask) {
	mask &= SPECIAL_ALL;
	unsigned out = 0;
	for (int m = 1; m < SPECIAL_NUM; m++) if (mask & SPECIAL_BIT(m)) out = special_toggle(out, m);
	return out;
}
static int special_first(unsigned mask) {
	for (int m = 1; m < SPECIAL_NUM; m++) if (mask & SPECIAL_BIT(m)) return m;
	return SPECIAL_NONE;
}
static const int SPECIAL_TEXT[SPECIAL_NUM] = { TEXT_OFF, TEXT_TOKKUN, TEXT_KANPEKI, TEXT_DORON, TEXT_STELTH,
	TEXT_HIDDEN, TEXT_FLASHLIGHT, TEXT_TIMED, TEXT_TIMED_HARD, TEXT_JUST, TEXT_SAFE, TEXT_AVALANCHE, TEXT_MINESWEEPER,
	TEXT_DYNAMIC_BEAT, TEXT_TIGHT, TEXT_PRACTICE };

// 改行(\n)で区切った文を 1 行ずつ、幅に収めて描く
static void draw_lines_fit(float x, float y, float size, float line_h, int color, const char* text, float max_w) {
	char line[256];
	for (const char* p = text; ; ) {
		const char* e = strchr(p, '\n');
		size_t n = e ? (size_t)(e - p) : strlen(p);
		if (n >= sizeof(line)) n = sizeof(line) - 1;
		memcpy(line, p, n);
		line[n] = 0;
		draw_text_fit(x, y, size, color, line, max_w, ALIGN_LEFT, 0.6f);
		if (!e) break;
		p = e + 1;
		y += line_h;
	}
}

// とくしゅの一覧(タッチで選ぶと下に説明を出す。決定・選んでいる項目をもう一度タッチ・枠の外のタッチで閉じる)
static void special_menu(const touchPosition& tp, u32 kDown) {
	const int NITEM = SPECIAL_PRACTICE;	// れんしゅうは別の項目なので一覧に出さない(いちばん最後)
	const int cols = 3, rows = (NITEM + cols - 1) / cols;
	const float iw = 98, ih = 24, gap = 3, dh = 40;
	const float pw = cols * iw + (cols - 1) * gap + 16, ph = rows * ih + (rows - 1) * gap + 16 + dh + 6;
	const float px = (BOTTOM_WIDTH - pw) / 2, py = (BOTTOM_HEIGHT - ph) / 2;
	draw_rect(0, 0, BOTTOM_WIDTH, BOTTOM_HEIGHT, 0x000000, 0.55f);
	draw_round_rect(px, py, pw, ph, 10, UI_PANEL_HI);
	bool close = false, touched = false;	// A / B は選曲画面の操作なので使わない
	for (int i = 0; i < NITEM; i++) {
		float x = px + 8 + (i % cols) * (iw + gap), y = py + 8 + (i / cols) * (ih + gap);
		bool on = i == SPECIAL_NONE ? g_opt.special == 0 : (g_opt.special & SPECIAL_BIT(i)) != 0;
		draw_round_rect(x, y, iw, ih, 8, on ? UI_ACCENT : UI_PANEL);
		draw_text_fit(x + iw / 2, y + 4, 0.45f, on ? UI_TEXT : UI_TEXT_SUB, tr(SPECIAL_TEXT[i]), iw - 8, ALIGN_CENTER, 0.4f);
		if ((kDown & KEY_TOUCH) && hit_click(tp, x, y, iw, ih)) {
			g_opt.special = i == SPECIAL_NONE ? 0 : special_toggle(g_opt.special, i);	// 重ねて選べる(同じ組は 1 つ)
			g_special_desc = i;
			touched = true;
		}
	}
	// 選んでいる項目の説明と決定ボタン
	const float dy = py + ph - 8 - dh, bw = 52, dw = pw - 16 - bw - 4;
	draw_round_rect(px + 8, dy, dw, dh, 8, UI_PANEL);
	draw_lines_fit(px + 14, dy + 5, 0.4f, 15, UI_TEXT, tr(TEXT_SP_DESC + (g_special_desc >= 0 ? g_special_desc : special_first(g_opt.special))), dw - 12);
	if (ui_button(px + 8 + dw + 4, dy, bw, dh, tr(TEXT_HINT_OK), true, tp, kDown, 0.45f)) close = true;
	else if ((kDown & KEY_TOUCH) && !touched && !hit_rect(tp, px, py, pw, ph)) close = true;
	if (close) g_special_menu = false;
}

static float g_skin_scroll = 0;
// スキンの一覧で選ぶもの
enum { SK_CHAR = 1, SK_DANCER, SK_TONE, SK_NOTE, SK_BG };
struct SkinOpt {
	bool* on; bool* random; std::string* id; std::vector<std::string>* pool;
	const std::vector<SkinEntry>* list;
	int off_text;	// 使わない時の名前(キャラクター・踊り子は OFF、ほかは本体のものなので「通常」)
};
static SkinOpt skin_opt(int k) {
	switch (k) {
	case SK_CHAR: return { &g_opt.disp_don, &g_opt.char_random, &g_opt.char_skin, &g_opt.char_pool, &donchan_skins(), TEXT_OFF };
	case SK_DANCER: return { &g_opt.disp_dancer, &g_opt.dancer_random, &g_opt.dancer_skin, &g_opt.dancer_pool, &dancer_skins(), TEXT_OFF };
	case SK_NOTE: return { &g_opt.note_on, &g_opt.note_random, &g_opt.note_skin, &g_opt.note_pool, &note_skins(), TEXT_SCORE_NORMAL };
	case SK_BG: return { &g_opt.bg_on, &g_opt.bg_random, &g_opt.bg_skin, &g_opt.bg_pool, &bg_skins(), TEXT_SCORE_NORMAL };
	default: return { &g_opt.tone_on, &g_opt.tone_random, &g_opt.tone, &g_opt.tone_pool, &tones(), TEXT_SCORE_NORMAL };
	}
}
static void skin_menu_open(int k) {	// SD に置いたばかりのスキンも出すように、一覧を作り直す
	switch (k) {
	case SK_CHAR: donchan_list_skins(); break;
	case SK_DANCER: dancer_list_skins(); break;
	case SK_NOTE: note_list(); break;
	case SK_BG: bgskin_list(); break;
	default: tone_list(); break;
	}
	g_skin_menu = k;
	g_skin_scroll = 0;
}
// 選んだスキンをその場で読む(書き直したスキンも、選び直せば読み直す)。読めなければ理由を返す
static std::string skin_apply(int k) {
	switch (k) {
	case SK_CHAR: donchan_free(); donchan_load(g_opt.char_skin); return donchan_error();
	case SK_DANCER: dancer_free(); dancer_load(g_opt.dancer_skin); return dancer_error();
	case SK_NOTE: note_apply(false, true); return note_error();
	case SK_BG: bgskin_apply(false, true); return bgskin_error();
	default: return tone_apply() ? "" : tr(TEXT_EXSE_NONE);
	}
}

// キャラクター・踊り子・音色などの今の表示(OFF か通常か、スキンの名前)
static std::string skin_label(int kind) {
	const SkinOpt o = skin_opt(kind);
	const bool on = *o.on, random = *o.random;
	const std::vector<std::string>& pool = *o.pool;
	const std::string& id = *o.id;
	const std::vector<SkinEntry>& list = *o.list;
	const int off_text = o.off_text;
	if (!on) return tr(off_text);
	if (random) {
		int c = 0;
		for (const SkinEntry& e : list) if (std::find(pool.begin(), pool.end(), e.id) != pool.end()) c++;
		return std::string(tr(TEXT_RANDOM)) + " (" + std::to_string(c ? c : (int)list.size()) + ")";
	}
	const SkinEntry* s = skin_find(list, id);
	if (!s && off_text != TEXT_OFF) return tr(off_text);	// 選んだものが消えている時は通常
	if (!s && !list.empty()) s = &list[0];
	return s ? s->name() : std::string("-");
}

// 設定の 1 行: 今のスキンを表示し、タッチで一覧を開く
static void skin_row(int row, int label, int kind, const touchPosition& tp, u32 kDown) {
	const float y = ROW_Y0 + ROW_STEP * row - g_row_off;
	draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(label), CTRL_X - 16);
	draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
	draw_text_fit(CTRL_X + CTRL_W / 2 - 8, y + 5, 0.45f, UI_TEXT, skin_label(kind).c_str(), CTRL_W - 40, ALIGN_CENTER);
	draw_text(CTRL_X + CTRL_W - 16, y + 5, 0.4f, UI_TEXT_SUB, "▼", ALIGN_CENTER);
	if ((kDown & KEY_TOUCH) && hit_click(tp, CTRL_X, y - 3, CTRL_W, 30)) skin_menu_open(kind);
}

// スキンの一覧(OFF・ランダムと、本体・SD のスキン。タッチで選ぶ)。見比べられるように、選んでも閉じない(「閉じる」か B、外のタッチで閉じる)
// ランダムの時は、スキンをタッチするたびに抽選へ入れる・外すを切り替える
// 入りきらない時はスクロールバー(▲▼・つまみのドラッグ)か十字キーの上下で送る
static bool g_skin_sb_drag = false;
static double g_tone_ka_at = -1;	// 音色の試聴で、カツを鳴らす時刻
static void skin_menu(const touchPosition& tp, u32 kDown) {
	const int kind = g_skin_menu;
	const SkinOpt o = skin_opt(kind);
	const bool normal = o.off_text != TEXT_OFF;	// 使わない時は本体のもの(音色・ノーツ・背景)
	const std::vector<SkinEntry>& list = *o.list;
	bool* on = o.on;
	std::string* id = o.id;
	bool* random = o.random;
	std::vector<std::string>& pool = *o.pool;
	const int head = normal && list.empty() ? 1 : 2;	// OFF(通常)・ランダム
	const int n = head + (int)list.size();
	const int vis_max = 6;
	const int vis = n < vis_max ? n : vis_max;
	const bool scroll = n > vis;
	const float ih = 24, gap = 3, step = ih + gap;
	const float iw = 220, sbw = scroll ? 18 : 0;
	const float fh = 36, pw = iw + sbw + 16, ph = vis * step - gap + 16 + fh + 6;	// fh: 下の見本と「閉じる」
	const float px = (BOTTOM_WIDTH - pw) / 2, py = (BOTTOM_HEIGHT - ph) / 2;
	const float ly = py + 8, lh = vis * step - gap;	// 項目を並べる所
	const float max_off = scroll ? (n - vis) * step : 0;
	if (kDown & KEY_DUP) g_skin_scroll -= step;
	if (kDown & KEY_DDOWN) g_skin_scroll += step;
	// スクロールバー
	const float sx = px + 8 + iw + 4, sw = 14;
	const float track_y = ly + SB_BTN_H + 2, track_h = lh - 2 * (SB_BTN_H + 2);
	const float thumb_h = scroll ? track_h * ((float)vis / n) : track_h;
	bool on_sb = false;
	if (scroll) {
		if ((kDown & KEY_TOUCH) && hit_click(tp, sx - 4, ly, sw + 8, SB_BTN_H)) { g_skin_scroll -= step; on_sb = true; }
		if ((kDown & KEY_TOUCH) && hit_click(tp, sx - 4, ly + lh - SB_BTN_H, sw + 8, SB_BTN_H)) { g_skin_scroll += step; on_sb = true; }
		if ((kDown & KEY_TOUCH) && hit_rect(tp, sx - 4, track_y, sw + 8, track_h)) { g_skin_sb_drag = true; on_sb = true; }
	}
	if (!(hidKeysHeld() & KEY_TOUCH)) g_skin_sb_drag = false;
	if (g_skin_sb_drag && track_h > thumb_h) g_skin_scroll = (tp.py - track_y - thumb_h / 2) / (track_h - thumb_h) * max_off;
	if (g_skin_scroll > max_off) g_skin_scroll = max_off;
	if (g_skin_scroll < 0) g_skin_scroll = 0;

	draw_rect(0, 0, BOTTOM_WIDTH, BOTTOM_HEIGHT, 0x000000, 0.55f);
	draw_round_rect(px, py, pw, ph, 10, UI_PANEL_HI);
	const SkinEntry* cur = skin_find(list, *id);
	if (!cur && !list.empty() && !normal) cur = &list[0];
	draw_clip_begin(px, ly, iw + 16, lh, BOTTOM_WIDTH);
	for (int i = 0; i < n; i++) {
		float x = px + 8, y = ly + i * step - g_skin_scroll;
		if (y + ih < ly || y > ly + lh) continue;
		const SkinEntry* s = i >= head ? &list[i - head] : NULL;
		const bool rnd = *on && *random;
		std::vector<std::string>::iterator it = s ? std::find(pool.begin(), pool.end(), s->id) : pool.end();
		const bool in_pool = it != pool.end();
		bool sel = i == 0 ? !*on : i == 1 ? rnd : rnd ? in_pool : (*on && cur == s);
		draw_round_rect(x, y, iw, ih, 8, sel ? UI_ACCENT : UI_PANEL);
		draw_text_fit(x + iw / 2, y + 5, 0.45f, sel ? UI_TEXT : UI_TEXT_SUB, s ? s->name().c_str() : tr(i == 0 ? o.off_text : TEXT_RANDOM), iw - (rnd ? 48 : 10), ALIGN_CENTER);
		if (s && rnd) {	// 抽選に入れるかのチェック
			draw_round_rect(x + 6, y + 5, 14, 14, 3, sel ? UI_TEXT : UI_TEXT_SUB);
			draw_round_rect(x + 8, y + 7, 10, 10, 2, sel ? UI_ACCENT : UI_PANEL);
			if (sel) draw_round_rect(x + 10, y + 9, 6, 6, 1, UI_TEXT);
		}
		if ((kDown & KEY_TOUCH) && !on_sb && hit_rect(tp, x, ly, iw, lh) && hit_click(tp, x, y, iw, ih)) {
			if (i == 1) {	// ランダムの ON / OFF。はじめは全部を抽選に入れる
				const bool now = !rnd;
				*on = now || !normal || cur != NULL; *random = now;	// 何も選ばずにランダムを切ったら通常に戻す
				bool any = false;
				for (const SkinEntry& e : list) if (std::find(pool.begin(), pool.end(), e.id) != pool.end()) any = true;
				if (now && !any) { pool.clear(); for (const SkinEntry& e : list) pool.push_back(e.id); }
				if (kind == SK_NOTE) note_apply();
				else if (kind == SK_BG) bgskin_apply();
				else if (kind == SK_TONE && !now) tone_apply();
				break;
			}
			if (s && rnd) {
				if (!in_pool) pool.push_back(s->id);
				else {
					int c = 0;
					for (const SkinEntry& e : list) if (std::find(pool.begin(), pool.end(), e.id) != pool.end()) c++;
					if (c > 1) pool.erase(it);	// 1 つは残す
				}
				if (kind == SK_NOTE) note_apply();	// 外したものが出ていたら、残りから選び直す
				else if (kind == SK_BG) bgskin_apply();
				break;
			}
			*on = s != NULL;
			if (normal) *random = false;
			if (s) *id = s->id;
			if (s || normal) {	// その場で読んでみて、書き方の間違いなどがあれば理由を出す
				const std::string err = skin_apply(kind);
				if (s && !err.empty()) select_toast(s->name() + "\n" + err, 8.0);
			}
			if (kind == SK_TONE) {	// ドン・カツの順に試聴する
				se_play(SOUND_DON);
				g_tone_ka_at = sys_time() + 0.4;
			}
			break;
		}
	}
	draw_clip_end();
	if (scroll) {
		draw_round_rect(sx, ly, sw, SB_BTN_H, 4, UI_PANEL);
		draw_text(sx + sw / 2, ly + 2, 0.38f, UI_TEXT, "▲", ALIGN_CENTER);
		draw_round_rect(sx, ly + lh - SB_BTN_H, sw, SB_BTN_H, 4, UI_PANEL);
		draw_text(sx + sw / 2, ly + lh - SB_BTN_H + 2, 0.38f, UI_TEXT, "▼", ALIGN_CENTER);
		draw_round_rect(sx + 3, track_y, sw - 6, track_h, (sw - 6) / 2, UI_PANEL);
		float ty = track_y + (max_off > 0 ? (track_h - thumb_h) * (g_skin_scroll / max_off) : 0);
		draw_round_rect(sx + 3, ty, sw - 6, thumb_h, (sw - 6) / 2, g_skin_sb_drag ? UI_ACCENT : UI_TEXT_SUB);
	}
	// 下の段: ノーツ・背景は今のものの見本。右に「閉じる」
	const float fy = ly + lh + 6;
	if (kind == SK_NOTE) {
		const int sp[] = { SPRITE_DON, SPRITE_KATSU, SPRITE_BIG_DON, SPRITE_BIG_KATSU };
		const float nx[] = { 21, 49, 84, 125 };
		draw_round_rect(px + 8, fy - 3, 142, fh + 6, 6, 0x10132A);
		for (int i = 0; i < 4; i++) draw_sprite(sp[i], px + 8 + nx[i] - 3, fy + fh / 2);
	}
	else if (kind == SK_BG) bgskin_draw_preview(px + 8, fy, fh, BOTTOM_WIDTH);
	const float cw = kind == SK_NOTE || kind == SK_BG ? 70 : pw - 16;
	const bool close = ui_button(px + pw - 8 - cw, fy + 4, cw, fh - 8, tr(TEXT_CLOSE), true, tp, kDown, 0.45f);
	// 「閉じる」・パネルの外のタッチ・B で閉じる(スクロールバーやパネルの余白では閉じない)
	if (close || (kDown & KEY_B) || ((kDown & KEY_TOUCH) && !hit_rect(tp, px, py, pw, ph))) {
		g_skin_menu = 0;
		g_skin_sb_drag = false;
	}
}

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
		if ((kDown & KEY_TOUCH) && hit_click(tp, x, y, iw, ih)) {
			g_opt.lang = i;
			touched_item = true;
		}
	}
	if (touched_item || (kDown & KEY_TOUCH)) g_lang_menu = false;
}

// 並べ替えの一覧(タッチで選ぶと閉じる。外をタッチしても閉じる)
static void sort_menu(const touchPosition& tp, u32 kDown) {
	const float iw = 200, ih = 30, gap = 4;
	const float pw = iw + 16, ph = SORT_NUM * ih + (SORT_NUM - 1) * gap + 16;
	const float px = (BOTTOM_WIDTH - pw) / 2, py = (BOTTOM_HEIGHT - ph) / 2;
	draw_rect(0, 0, BOTTOM_WIDTH, BOTTOM_HEIGHT, 0x000000, 0.55f);
	draw_round_rect(px, py, pw, ph, 10, UI_PANEL_HI);
	for (int i = 0; i < SORT_NUM; i++) {
		const float x = px + 8, y = py + 8 + i * (ih + gap);
		const bool on = g_opt.song_sort == i;
		draw_round_rect(x, y, iw, ih, 8, on ? UI_ACCENT : UI_PANEL);
		draw_text_fit(x + iw / 2, y + 7, 0.48f, on ? UI_TEXT : UI_TEXT_SUB, tr(TEXT_SORT_FOLDER + i), iw - 12, ALIGN_CENTER);
		if ((kDown & KEY_TOUCH) && hit_click(tp, x, y, iw, ih)) g_opt.song_sort = i;
	}
	if (kDown & KEY_TOUCH) g_sort_menu = false;
}

void option_draw(const touchPosition& tp, u32 kDown_in) {

	char buf[64];
	int t;
	// 言語の一覧を開いている間は、後ろの項目はタッチに反応させない
	const bool lmenu = g_lang_menu, smenu = g_special_menu, omenu = g_sort_menu;	// 開いたフレームのタッチで閉じないよう、始めの状態で決める
	const int kmenu = g_skin_menu;
	if (g_tone_ka_at >= 0 && sys_time() >= g_tone_ka_at) {
		if (sys_time() < g_tone_ka_at + 0.5) se_play(SOUND_KATSU);
		g_tone_ka_at = -1;
	}
	const bool menu = lmenu || smenu || omenu || kmenu;
	u32 kDown = menu ? 0 : kDown_in;

	ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);

	// ---- スクロールバー(詳細タブと表示タブ)
	{
		const int rows = g_page == 2 ? DETAIL_ROWS : g_page == 5 ? 11 : 0;	// 表示タブは 10 項目と説明
		const float view = BOTTOM_HEIGHT - TAB_H;
		const float content = rows > 0 ? ROW_Y0 + ROW_STEP * rows - 6 - TAB_H + 4 : view;
		const float max_off = content > view ? content - view : 0;
		float& off = g_page == 5 ? g_disp_scroll : g_detail_scroll;
		const float track_y = SB_TOP + SB_BTN_H + 2, track_h = SB_BOTTOM - SB_BTN_H - 2 - track_y;
		const float thumb_h = track_h * (view / (view + max_off));
		u32 held = hidKeysHeld();
		if (max_off > 0) {
			if ((kDown & KEY_TOUCH) && hit_click(tp, SB_X - 4, SB_TOP, SB_W + 8, SB_BTN_H)) off -= ROW_STEP;
			if ((kDown & KEY_TOUCH) && hit_click(tp, SB_X - 4, SB_BOTTOM - SB_BTN_H, SB_W + 8, SB_BTN_H)) off += ROW_STEP;
			if ((kDown & KEY_TOUCH) && hit_rect(tp, SB_X - 4, track_y, SB_W + 8, track_h)) g_sb_drag = true;
		}
		if (!(held & KEY_TOUCH) || menu) g_sb_drag = false;
		if (g_sb_drag && track_h > thumb_h) off = (tp.py - track_y - thumb_h / 2) / (track_h - thumb_h) * max_off;
		if (off < 0) off = 0;
		if (off > max_off) off = max_off;
		g_row_off = (g_page == 2 || g_page == 5) ? off : 0;

		// 描く(スクロールできないタブでは出さない。項目の並びはどのタブも同じ)
		const bool on = max_off > 0;
		const int fg = UI_TEXT;
		if (on) {
		draw_round_rect(SB_X, SB_TOP, SB_W, SB_BTN_H, 4, UI_PANEL);
		draw_text(SB_X + SB_W / 2, SB_TOP + 2, 0.38f, fg, "▲", ALIGN_CENTER);
		draw_round_rect(SB_X, SB_BOTTOM - SB_BTN_H, SB_W, SB_BTN_H, 4, UI_PANEL);
		draw_text(SB_X + SB_W / 2, SB_BOTTOM - SB_BTN_H + 2, 0.38f, fg, "▼", ALIGN_CENTER);
		draw_round_rect(SB_X + 3, track_y, SB_W - 6, track_h, (SB_W - 6) / 2, UI_PANEL);
		float ty = track_y + (max_off > 0 ? (track_h - thumb_h) * (off / max_off) : 0);
		draw_round_rect(SB_X + 3, ty, SB_W - 6, thumb_h, (SB_W - 6) / 2, g_sb_drag ? UI_ACCENT : UI_PANEL_HI);
		}
	}

	// 項目は、タブとスクロールバーの所のタッチには反応させない。タブの下に隠れた所は描かない
	const u32 kDownTabs = kDown;
	if (tp.py < TAB_H + 2 || tp.px >= SB_X - 3 || g_sb_drag) kDown &= ~KEY_TOUCH;
	draw_clip_begin(0, TAB_H, SB_X - 2, BOTTOM_HEIGHT - TAB_H, BOTTOM_WIDTH);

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
			bool on[] = { !g_opt.swap, g_opt.swap };
			t = row_choices(2, tr(TEXT_SWAP), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.swap = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_R25), tr(TEXT_R50) };
			bool on[] = { g_opt.random == 0, g_opt.random == 0.25, g_opt.random == 0.5 };
			t = row_choices(3, tr(TEXT_RANDOM), n, on, 3, tp, kDown);
			if (t == 0) g_opt.random = 0;
			else if (t == 1) g_opt.random = 0.25;
			else if (t == 2) g_opt.random = 0.5;
		}
		{	// 曲の検索(選曲画面の Y と同じ)。タッチでキーボードを開く
			float y = ROW_Y0 + ROW_STEP * 4;
			draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(TEXT_SEARCH), CTRL_X - 16);
			draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
			draw_circle(CTRL_X + 14, y + 11, 4.5f, UI_TEXT_SUB);	// 虫めがね
			draw_circle(CTRL_X + 14, y + 11, 3, UI_PANEL);
			C2D_DrawLine(CTRL_X + 17, y + 14, color_rgb(UI_TEXT_SUB), CTRL_X + 20, y + 17, color_rgb(UI_TEXT_SUB), 1.8f, 0.0f);
			const char* q = select_query();
			if (q[0]) draw_text_fit(CTRL_X + 26, y + 5, 0.45f, UI_TEXT, q, CTRL_W - 34);
			else draw_text_fit(CTRL_X + 26, y + 5, 0.42f, UI_TEXT_SUB, tr(TEXT_SEARCH_HINT), CTRL_W - 34);
			if ((kDown & KEY_TOUCH) && hit_click(tp, CTRL_X, y - 3, CTRL_W, 30)) select_request_search();
		}
		{	// 選曲画面の並べ替え: タッチで一覧を開く
			float y = ROW_Y0 + ROW_STEP * 5;
			draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(TEXT_SORT), CTRL_X - 16);
			draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
			draw_text_fit(CTRL_X + CTRL_W / 2 - 8, y + 5, 0.45f, UI_TEXT, tr(TEXT_SORT_FOLDER + g_opt.song_sort), CTRL_W - 40, ALIGN_CENTER);
			draw_text(CTRL_X + CTRL_W - 16, y + 5, 0.4f, UI_TEXT_SUB, "▼", ALIGN_CENTER);
			if ((kDown & KEY_TOUCH) && hit_click(tp, CTRL_X, y - 3, CTRL_W, 30)) g_sort_menu = true;
		}
		{	// 言語: 今の言語を表示し、タッチで一覧を開く
			float y = ROW_Y0 + ROW_STEP * 6;
			draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(TEXT_LANG), CTRL_X - 16);
			draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
			draw_lang_name(cur_lang(), CTRL_X + CTRL_W / 2 - 8, y + 5, 0.45f, UI_TEXT, CTRL_W - 40);
			draw_text(CTRL_X + CTRL_W - 16, y + 5, 0.4f, UI_TEXT_SUB, "▼", ALIGN_CENTER);
			if ((kDown & KEY_TOUCH) && hit_click(tp, CTRL_X, y - 3, CTRL_W, 30)) g_lang_menu = true;
		}
		break;
	}
	case 2: {
		bool tv, trs;
		{	// とくしゅ: 今の設定を表示し、タッチで一覧を開く
			float y = ROW_Y0 + ROW_STEP * 0 - g_row_off;
			draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(TEXT_SPECIAL), CTRL_X - 16);
			draw_round_rect(CTRL_X, y, CTRL_W, 24, 12, UI_PANEL);
			int cnt = 0;
			for (int m = 1; m < SPECIAL_NUM; m++) if (g_opt.special & SPECIAL_BIT(m)) cnt++;
			char sbuf[96];	// 1 つならその名前、2 つ以上なら「はじめの名前 +残りの数」
			if (cnt <= 1) snprintf(sbuf, sizeof(sbuf), "%s", tr(SPECIAL_TEXT[special_first(g_opt.special)]));
			else snprintf(sbuf, sizeof(sbuf), "%s +%d", tr(SPECIAL_TEXT[special_first(g_opt.special)]), cnt - 1);
			draw_text_fit(CTRL_X + CTRL_W / 2 - 8, y + 5, 0.45f, UI_TEXT, sbuf, CTRL_W - 40, ALIGN_CENTER);
			draw_text(CTRL_X + CTRL_W - 16, y + 5, 0.4f, UI_TEXT_SUB, "▼", ALIGN_CENTER);
			if ((kDown & KEY_TOUCH) && hit_click(tp, CTRL_X, y - 3, CTRL_W, 30)) { g_special_menu = true; g_special_desc = -1; }
		}
		{	// れんしゅう(とくしゅとは別に、重ねて使える)
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.practice, g_opt.practice };
			t = row_choices(1, tr(TEXT_PRACTICE), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.practice = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.disp_fps, g_opt.disp_fps };
			t = row_choices(2, tr(TEXT_DISP_FPS), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.disp_fps = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_SCORE_NORMAL), tr(TEXT_SCORE_SHINUCHI) };
			bool on[] = { !g_opt.shinuchi, g_opt.shinuchi };
			t = row_choices(3, tr(TEXT_SCORE_MODE), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.shinuchi = (t == 1);
		}
		{	// STYLE:Double の譜面で遊ぶ側
			const char* n[] = { "1P", "2P" };
			bool on[] = { g_opt.player != 2, g_opt.player == 2 };
			t = row_choices(4, tr(TEXT_PLAYER), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.player = t + 1;
		}

		snprintf(buf, sizeof(buf), "%.2f", g_opt.speed);
		row_value(5, tr(TEXT_SPEED), buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_SPEED;
		if (trs) g_opt.speed = 1.0;

		snprintf(buf, sizeof(buf), "%s", song_speed_text(g_opt.song_speed).c_str());	// 曲そのものの速さ(音の高さも変わる)
		row_value(6, tr(TEXT_PR_SONG_SPEED), buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_SONG_SPEED;
		if (trs) { g_opt.song_speed = 1.0; music_set_speed(1.0f); }

		if (g_opt.offset == 0) snprintf(buf, sizeof(buf), "±%.3f", g_opt.offset);
		else snprintf(buf, sizeof(buf), "%+.3f", g_opt.offset);
		row_value(7, "offset", buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_OFFSET;
		if (trs) g_opt.offset = 0;

		{	// オフセット調整(音に合わせて叩いたずれから offset を決める。OpenTaiko と同じ)
			float y = ROW_Y0 + ROW_STEP * 8 - g_row_off;
			draw_text_fit(10, y + 5, OPT_TEXT_SIZE, UI_TEXT, tr(TEXT_CALIB), CTRL_X - 16);
			if (ui_button(CTRL_X, y, CTRL_W, 24, tr(TEXT_CALIB_START), false, tp, kDown, 0.45f)) g_calib_req = true;
		}

		{	// ポーズから再開する時のカウントダウン
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.resume_count, g_opt.resume_count };
			t = row_choices(9, tr(TEXT_RESUME_COUNT), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.resume_count = (t == 1);
		}
		{
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.preview, g_opt.preview };
			t = row_choices(10, tr(TEXT_PREVIEW), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.preview = (t == 1);
		}
		{	// 選曲画面の操作ガイド
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.disp_key_guide, g_opt.disp_key_guide };
			t = row_choices(11, tr(TEXT_KEY_GUIDE), n, on, 2, tp, kDown);
			if (t >= 0) g_opt.disp_key_guide = (t == 1);
		}
		skin_row(12, TEXT_TONE, SK_TONE, tp, kDown);	// 音色(ドン・カツの音)
		{	// 効果音の差し替え(TJAP と同じ sdmc:/tjafiles/theme2/)。切り替えたらすぐ読み直す
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !g_opt.exse, g_opt.exse };
			t = row_choices(13, tr(TEXT_EXSE), n, on, 2, tp, kDown);
			if (t >= 0 && g_opt.exse != (t == 1)) {
				g_opt.exse = (t == 1);
				audio_reload_se(g_opt.exse);
				if (g_opt.exse) {	// 読めたファイル名(無ければその旨)を上画面に出す
					const char* names[32];
					int n = se_theme_loaded(names, 32);
					std::string msg;
					if (n == 0) msg = std::string(tr(TEXT_EXSE_NONE)) + "\nsdmc:/tjafiles/theme2/";
					else {
						msg = tr(TEXT_EXSE_LOADED);
						std::string line;	// ファイル名は、幅に収まるように折り返す
						for (int i = 0; i < n; i++) {
							std::string add = line.empty() ? names[i] : line + ", " + names[i];
							float w, h;
							text_size(add.c_str(), 0.48f, &w, &h);
							if (!line.empty() && w > TOP_WIDTH - 70) { msg += "\n" + line + ","; line = names[i]; }
							else line = add;
						}
						msg += "\n" + line;
					}
					select_toast(msg, 4.0);
				}
			}
		}

		snprintf(buf, sizeof(buf), "%d", g_opt.buffer_size);
		row_value(14, tr(TEXT_BUFFERSIZE), buf, &tv, &trs, tp, kDown);
		if (tv) g_num_req = NF_BUFFER;
		if (trs) g_opt.buffer_size = DEFAULT_BUFFER_SIZE;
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
		draw_text_fit((SB_X - 2) / 2, oy + 2, 0.4f, UI_TEXT_SUB, tr(TEXT_KEYS_HINT), SB_X - 10, ALIGN_CENTER);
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
		skin_row(0, TEXT_DISP_DON, SK_CHAR, tp, kDown);
		skin_row(1, TEXT_DISP_DANCER, SK_DANCER, tp, kDown);
		skin_row(2, TEXT_NOTE_SKIN, SK_NOTE, tp, kDown);
		skin_row(3, TEXT_BG_SKIN, SK_BG, tp, kDown);
		bool* flags[6] = { &g_opt.disp_senote, &g_opt.note_anim, &g_opt.disp_title, &g_opt.disp_progress, &g_opt.disp_judge_count, &g_opt.branch_guide };
		const int labels[6] = { TEXT_DISP_SENOTE, TEXT_DISP_NOTE_ANIM, TEXT_DISP_TITLE, TEXT_DISP_PROGRESS, TEXT_DISP_JUDGE_COUNT, TEXT_BRANCH_GUIDE };
		for (int i = 0; i < 6; i++) {
			bool* top = flags[i] == &g_opt.disp_title ? &g_opt.title_top : flags[i] == &g_opt.disp_progress ? &g_opt.progress_top :
				flags[i] == &g_opt.disp_judge_count ? &g_opt.judge_top : NULL;
			if (top) {	// 曲名・進み具合・判定数: OFF / 下 / 上
				const char* n3[] = { tr(TEXT_OFF), tr(TEXT_POS_BOTTOM), tr(TEXT_POS_TOP) };
				bool on3[] = { !*flags[i], *flags[i] && !*top, *flags[i] && *top };
				t = row_choices(i + 4, tr(labels[i]), n3, on3, 3, tp, kDown);
				if (t >= 0) { *flags[i] = t > 0; if (t > 0) *top = t == 2; }
				continue;
			}
			const char* n[] = { tr(TEXT_OFF), tr(TEXT_ON) };
			bool on[] = { !*flags[i], *flags[i] };
			t = row_choices(i + 4, tr(labels[i]), n, on, 2, tp, kDown);
			if (t >= 0) *flags[i] = (t == 1);
		}
		draw_text(10, ROW_Y0 + ROW_STEP * 10 + 6 - g_row_off, 0.42f, UI_TEXT_SUB, tr(TEXT_DISP_HINT));
		break;
	}
	}

	draw_clip_end();
	kDown = kDownTabs;

	// タブ
	const int tabs[MAX_OPTION_PAGE] = { TEXT_TAB_BASIC, TEXT_TAB_DETAIL, TEXT_TAB_JUDGE, TEXT_TAB_KEYS, TEXT_TAB_DISPLAY };
	draw_rect(0, 0, BOTTOM_WIDTH, TAB_H, 0x000000, 0.35f);
	float tw = BOTTOM_WIDTH / (float)MAX_OPTION_PAGE;
	for (int i = 0; i < MAX_OPTION_PAGE; i++) {
		bool on = (g_page == i + 1);
		draw_text_fit(tw * i + tw / 2, 6, 0.5f, on ? UI_TEXT : UI_TEXT_DIM, tr(tabs[i]), tw - 8, ALIGN_CENTER);
		if (on) draw_round_rect(tw * i + 14, TAB_H - 4, tw - 28, 3, 1.5f, UI_ACCENT);
		if ((kDown & KEY_TOUCH) && hit_click(tp, tw * i, 0, tw, TAB_H + 4)) g_page = i + 1;
	}

	if (lmenu) lang_menu(tp, kDown_in);
	else if (smenu) special_menu(tp, kDown_in);
	else if (omenu) sort_menu(tp, kDown_in);
	else if (kmenu) skin_menu(tp, kDown_in);
}
