// Text the recomp adds to the menus in the game's other languages. The game's own menus say "du" in German and use
// its names for gadgets and controls where it has them.
#include "common/translations.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <mutex>
#include <unordered_map>

#include "common/options.h"

namespace {

// French, German, Italian, Spanish, Dutch, Swedish
constexpr int kLanguageCount = 6;
struct Entry {
    std::string_view english;
    std::u16string_view text[kLanguageCount];
};
constexpr Entry kEntries[] = {
    // pages, sections and the panel's own
    {"GAME SETTINGS", {u"Paramètres du jeu", u"Spieleinstellungen", u"Impostazioni di gioco", u"Configuración del juego", u"Spelinstellingen", u"Spelinställningar"}},
    {"MOUSE AND KEYBOARD", {u"Souris et clavier", u"Maus und Tastatur", u"Mouse e tastiera", u"Ratón y teclado", u"Muis en toetsenbord", u"Mus och tangentbord"}},
    {"CONTROLLER", {u"Manette", u"Controller", u"Controller", u"Controlador", u"Controller", u"Handkontroll"}},
    {"ACHIEVEMENTS", {u"Succès", u"Erfolge", u"Obiettivi sbloccabili", u"Logros", u"Prestaties", u"Prestationer"}},
    {"ACHIEVEMENT UNLOCKED", {u"Succès déverrouillé", u"Erfolg freigeschaltet", u"Obiettivo sbloccato", u"Logro desbloqueado", u"Prestatie vrijgespeeld", u"Prestation upplåst"}},
    {"UNLOCKED", {u"Déverrouillé", u"Freigeschaltet", u"Sbloccato", u"Desbloqueado", u"Vrijgespeeld", u"Upplåst"}},
    {"LOCKED", {u"Verrouillé", u"Gesperrt", u"Bloccato", u"Bloqueado", u"Vergrendeld", u"Låst"}},
    {"Achievements", {u"Succès", u"Erfolge", u"Obiettivi sbloccabili", u"Logros", u"Prestaties", u"Prestationer"}},
    {"See what you have unlocked.", {u"Voyez ce que vous avez déverrouillé.", u"Sieh dir deine Erfolge an.", u"Guarda cosa hai sbloccato.", u"Mira lo que has desbloqueado.", u"Bekijk wat je hebt vrijgespeeld.", u"Se vad du har låst upp."}},
    {"SCREENSHOT", {u"Capture d'écran", u"Screenshot", u"Schermata", u"Captura de pantalla", u"Schermafbeelding", u"Skärmbild"}},
    {"SCREENSHOT SAVED", {u"Capture enregistrée", u"Screenshot gespeichert", u"Schermata salvata", u"Captura guardada", u"Schermafbeelding opgeslagen", u"Skärmbild sparad"}},
    {"SHARP MUZZLE FLASHES", {u"Flammes de tir nettes", u"Scharfes Mündungsfeuer", u"Vampate di sparo nitide", u"Fogonazos nítidos", u"Scherp mondingsvuur", u"Skarpa mynningsflammor"}},
    {"MODERN BUTTON PICTURES", {u"Icônes de boutons modernes", u"Moderne Tastensymbole", u"Icone pulsanti moderne", u"Iconos de botones modernos", u"Moderne knopsymbolen", u"Moderna knappbilder"}},
    {"QUICK SAVE", {u"Sauvegarde rapide", u"Schnellspeichern", u"Salvataggio rapido", u"Guardado rápido", u"Snel opslaan", u"Snabbspara"}},
    {"QUICK LOAD", {u"Chargement rapide", u"Schnellladen", u"Caricamento rapido", u"Carga rápida", u"Snel laden", u"Snabbladda"}},
    {"CHECKPOINT", {u"Point de contrôle", u"Kontrollpunkt", u"Punto di controllo", u"Punto de control", u"Controlepunt", u"Kontrollpunkt"}},
    {"RESTART SECTION", {u"Recommencer la section", u"Abschnitt neu starten", u"Ricomincia sezione", u"Reiniciar sección", u"Deel opnieuw", u"Börja om delen"}},
    {"RESTART LEVEL", {u"Recommencer le niveau", u"Level neu starten", u"Ricomincia livello", u"Reiniciar nivel", u"Level opnieuw", u"Börja om nivån"}},
    {"LOAD QUICK SAVE", {u"Chargement rapide", u"Schnellladen", u"Caricamento rapido", u"Carga rápida", u"Snel laden", u"Snabbladda"}},
    {"QUIT", {u"Quitter", u"Beenden", u"Esci", u"Salir", u"Afsluiten", u"Avsluta"}},
    {"LAST CHECKPOINT", {u"Dernier point de contrôle", u"Letzter Kontrollpunkt", u"Ultimo punto di controllo", u"Último punto de control", u"Laatste controlepunt", u"Senaste kontrollpunkt"}},
    {"GAME SAVED", {u"Partie sauvegardée", u"Spiel gespeichert", u"Partita salvata", u"Partida guardada", u"Spel opgeslagen", u"Spelet sparat"}},
    {"GAME LOADED", {u"Partie chargée", u"Spiel geladen", u"Partita caricata", u"Partida cargada", u"Spel geladen", u"Spelet laddat"}},
    {"CAN'T SAVE NOW", {u"Sauvegarde impossible ici", u"Speichern gerade nicht möglich", u"Impossibile salvare ora", u"No se puede guardar ahora", u"Opslaan kan nu niet", u"Går inte att spara nu"}},
    {"CAN'T LOAD NOW", {u"Chargement impossible ici", u"Laden gerade nicht möglich", u"Impossibile caricare ora", u"No se puede cargar ahora", u"Laden kan nu niet", u"Går inte att ladda nu"}},
    {"NO QUICK SAVE", {u"Aucune sauvegarde rapide", u"Kein Schnellspeicherstand", u"Nessun salvataggio rapido", u"No hay guardado rápido", u"Geen snelle opslag", u"Ingen snabbsparning"}},
    {"PHOTO MODE", {u"Mode photo", u"Fotomodus", u"Modalità foto", u"Modo foto", u"Fotomodus", u"Fotoläge"}},
    {"EXPOSURE", {u"Exposition", u"Belichtung", u"Esposizione", u"Exposición", u"Belichting", u"Exponering"}},
    {"LOOK", {u"Style", u"Stil", u"Stile", u"Estilo", u"Stijl", u"Stil"}},
    {"SHOW BOND", {u"Afficher Bond", u"Bond zeigen", u"Mostra Bond", u"Mostrar a Bond", u"Bond tonen", u"Visa Bond"}},
    {"NATURAL", {u"Naturel", u"Natürlich", u"Naturale", u"Natural", u"Natuurlijk", u"Naturlig"}},
    {"WARM", {u"Chaud", u"Warm", u"Caldo", u"Cálido", u"Warm", u"Varm"}},
    {"COOL", {u"Froid", u"Kühl", u"Freddo", u"Frío", u"Koel", u"Kall"}},
    {"VIVID", {u"Vif", u"Lebhaft", u"Vivace", u"Vivo", u"Levendig", u"Livfull"}},
    {"FADED", {u"Délavé", u"Verblasst", u"Sbiadito", u"Desvaído", u"Vervaagd", u"Blek"}},
    {"BLACK AND WHITE", {u"Noir et blanc", u"Schwarzweiß", u"Bianco e nero", u"Blanco y negro", u"Zwart-wit", u"Svartvitt"}},
    {"SEPIA", {u"Sépia", u"Sepia", u"Seppia", u"Sepia", u"Sepia", u"Sepia"}},
    {"RAGDOLLS", {u"Corps désarticulés", u"Ragdolls", u"Corpi inerti", u"Cuerpos inertes", u"Ragdolls", u"Trasdockor"}},
    {"FEET ON SLOPES AND STEPS", {u"Pieds sur pentes et marches", u"Füße auf Schrägen und Stufen", u"Piedi su pendii e gradini", u"Pies en cuestas y escalones", u"Voeten op hellingen en treden", u"Fötter på sluttningar och trappsteg"}},
    {"DISPLAY", {u"Affichage", u"Anzeige", u"Video", u"Pantalla", u"Weergave", u"Bild"}},
    {"GRAPHICS", {u"Graphismes", u"Grafik", u"Grafica", u"Gráficos", u"Grafisch", u"Grafik"}},
    {"GAMEPLAY", {u"Jouabilité", u"Gameplay", u"Gameplay", u"Jugabilidad", u"Gameplay", u"Spel"}},
    {"GENERAL", {u"Général", u"Allgemein", u"Generale", u"General", u"Algemeen", u"Allmänt"}},
    {"INPUT DEVICES", {u"Périphériques", u"Eingabegeräte", u"Dispositivi di input", u"Dispositivos de entrada", u"Invoerapparaten", u"Inmatningsenheter"}},
    {"TEXTURES", {u"Textures", u"Texturen", u"Texture", u"Texturas", u"Textures", u"Texturer"}},
    {"MOUSE", {u"Souris", u"Maus", u"Mouse", u"Ratón", u"Muis", u"Mus"}},
    {"KEYBOARD", {u"Clavier", u"Tastatur", u"Tastiera", u"Teclado", u"Toetsenbord", u"Tangentbord"}},
    {"GYRO", {u"Gyroscope", u"Gyroskop", u"Giroscopio", u"Giroscopio", u"Gyroscoop", u"Gyroskop"}},
    {"BUTTONS", {u"Boutons", u"Tasten", u"Pulsanti", u"Botones", u"Knoppen", u"Knappar"}},
    {"DRIVING", {u"Conduite", u"Fahren", u"Guida", u"Conducción", u"Rijden", u"Körning"}},
    {"RESTORE DEFAULTS", {u"Rétablir les valeurs par défaut", u"Standard wiederherstellen", u"Ripristina predefiniti", u"Restaurar predeterminados", u"Standaardwaarden herstellen", u"Återställ standardvärden"}},
    {"RESTORE ALL DEFAULTS?", {u"Tout rétablir par défaut ?", u"Alles auf Standard zurücksetzen?", u"Ripristinare tutto?", u"¿Restaurar todo lo predeterminado?", u"Alles naar standaard herstellen?", u"Återställa alla standardvärden?"}},
    {"YES", {u"Oui", u"Ja", u"Sì", u"Sí", u"Ja", u"Ja"}},
    {"NO", {u"Non", u"Nein", u"No", u"No", u"Nee", u"Nej"}},
    {"SETTINGS", {u"Paramètres", u"Einstellungen", u"Impostazioni", u"Configuración", u"Instellingen", u"Inställningar"}},
    {"Back", {u"Retour", u"Zurück", u"Indietro", u"Atrás", u"Terug", u"Tillbaka"}},
    {"Done", {u"Terminé", u"Fertig", u"Fatto", u"Hecho", u"Klaar", u"Klar"}},
    {"Defaults", {u"Par défaut", u"Standard", u"Predefiniti", u"Por defecto", u"Standaard", u"Standard"}},
    {"Apply", {u"Appliquer", u"Übernehmen", u"Applica", u"Aplicar", u"Toepassen", u"Verkställ"}},
    {"PRESS A KEY", {u"Appuyez sur une touche", u"Taste drücken", u"Premi un tasto", u"Pulsa una tecla", u"Druk op een toets", u"Tryck på en tangent"}},
    {"UNBOUND", {u"Non assigné", u"Nicht belegt", u"Non assegnato", u"Sin asignar", u"Niet toegewezen", u"Ej tilldelad"}},
    {"Press a key or mouse button to bind, Escape cancels", {u"Appuyez sur une touche ou un bouton de souris, Échap pour annuler", u"Taste oder Maustaste drücken, Escape bricht ab", u"Premi un tasto o un pulsante del mouse, Esc per annullare", u"Pulsa una tecla o un botón del ratón, Escape cancela", u"Druk op een toets of muisknop, Escape annuleert", u"Tryck på en tangent eller musknapp, Escape avbryter"}},
    {"PRESS A BUTTON", {u"Appuyez sur un bouton", u"Taste drücken", u"Premi un pulsante", u"Pulsa un botón", u"Druk op een knop", u"Tryck på en knapp"}},
    {"Press a controller button to bind, Escape cancels", {u"Appuyez sur un bouton de la manette, Échap pour annuler", u"Controller-Taste drücken, Escape bricht ab", u"Premi un pulsante del controller, Esc per annullare", u"Pulsa un botón del controlador, Escape cancela", u"Druk op een controllerknop, Escape annuleert", u"Tryck på en knapp på handkontrollen, Escape avbryter"}},
    {"Right click or Delete clears the key", {u"Clic droit ou Suppr pour effacer la touche", u"Rechtsklick oder Entf löscht die Taste", u"Clic destro o Canc per cancellare il tasto", u"Clic derecho o Supr borra la tecla", u"Rechtsklik of Delete wist de toets", u"Högerklicka eller Delete rensar tangenten"}},
    {"SEARCH SETTINGS", {u"Rechercher un paramètre", u"Einstellungen suchen", u"Cerca impostazioni", u"Buscar ajustes", u"Instellingen zoeken", u"Sök inställningar"}},
    {"NO SETTINGS MATCH", {u"Aucun paramètre trouvé", u"Keine passende Einstellung", u"Nessuna impostazione trovata", u"Ningún ajuste coincide", u"Geen instellingen gevonden", u"Inga inställningar matchar"}},
    {"Escape clears the search", {u"Échap efface la recherche", u"Escape löscht die Suche", u"Esc cancella la ricerca", u"Escape borra la búsqueda", u"Escape wist de zoekopdracht", u"Escape rensar sökningen"}},

    // GAME SETTINGS rows
    {"MONITOR", {u"Écran", u"Monitor", u"Monitor", u"Monitor", u"Monitor", u"Bildskärm"}},
    {"DISPLAY MODE", {u"Mode d'affichage", u"Anzeigemodus", u"Modalità schermo", u"Modo de pantalla", u"Weergavemodus", u"Visningsläge"}},
    {"RESOLUTION", {u"Résolution", u"Auflösung", u"Risoluzione", u"Resolución", u"Resolutie", u"Upplösning"}},
    {"RENDER RESOLUTION", {u"Résolution de rendu", u"Render-Auflösung", u"Risoluzione di rendering", u"Resolución de renderizado", u"Renderresolutie", u"Renderingsupplösning"}},
    {"FIELD OF VIEW", {u"Champ de vision", u"Sichtfeld", u"Campo visivo", u"Campo de visión", u"Gezichtsveld", u"Synfält"}},
    {"VIEWMODEL FIELD OF VIEW", {u"Champ de vision de l'arme", u"Waffen-Sichtfeld", u"Campo visivo dell'arma", u"Campo de visión del arma", u"Gezichtsveld van wapen", u"Vapnets synfält"}},
    {"HUD", {u"Interface", u"HUD", u"HUD", u"HUD", u"HUD", u"HUD"}},
    {"CROSSHAIR TYPE", {u"Type de viseur", u"Fadenkreuztyp", u"Tipo di mirino", u"Tipo de mira", u"Type richtkruis", u"Typ av sikte"}},
    {"CROSS (DEFAULT)", {u"Croix (par défaut)", u"Kreuz (Standard)", u"Croce (predefinito)", u"Cruz (por defecto)", u"Kruis (standaard)", u"Kors (standard)"}},
    {"DOT", {u"Point", u"Punkt", u"Punto", u"Punto", u"Punt", u"Punkt"}},
    {"RING", {u"Anneau", u"Ring", u"Anello", u"Anillo", u"Ring", u"Ring"}},
    {"CROSS AND DOT", {u"Croix et point", u"Kreuz und Punkt", u"Croce e punto", u"Cruz y punto", u"Kruis en punt", u"Kors och punkt"}},
    {"CROSS WITHOUT TOP", {u"Croix sans haut", u"Kreuz ohne oben", u"Croce senza alto", u"Cruz sin arriba", u"Kruis zonder boven", u"Kors utan topp"}},
    {"CROSSHAIR COLOUR", {u"Couleur du viseur", u"Fadenkreuzfarbe", u"Colore del mirino", u"Color de la mira", u"Kleur van richtkruis", u"Siktets färg"}},
    {"CROSSHAIR SIZE", {u"Taille du viseur", u"Fadenkreuzgröße", u"Dimensione del mirino", u"Tamaño de la mira", u"Grootte van richtkruis", u"Siktets storlek"}},
    {"CROSSHAIR WIDTH", {u"Épaisseur du viseur", u"Fadenkreuzbreite", u"Spessore del mirino", u"Grosor de la mira", u"Dikte van richtkruis", u"Siktets tjocklek"}},
    {"CROSSHAIR OUTLINE", {u"Contour du viseur", u"Fadenkreuzkontur", u"Contorno del mirino", u"Contorno de la mira", u"Omlijning van richtkruis", u"Siktets kontur"}},
    {"RED", {u"Rouge", u"Rot", u"Rosso", u"Rojo", u"Rood", u"Röd"}},
    {"MULTIPLAYER HEALTH BAR", {u"Barre de santé en multijoueur", u"Mehrspieler-Lebensanzeige", u"Barra salute multigiocatore", u"Barra de salud en multijugador", u"Gezondheidsbalk in multiplayer", u"Hälsomätare i flerspelarläge"}},
    {"SINGLE PLAYER HEALTH BAR", {u"Barre de santé en solo", u"Einzelspieler-Lebensanzeige", u"Barra salute giocatore singolo", u"Barra de salud en un jugador", u"Gezondheidsbalk voor één speler", u"Hälsomätare för en spelare"}},
    {"SINGLE PLAYER AMMO COUNTER", {u"Compteur de munitions en solo", u"Einzelspieler-Munitionsanzeige", u"Contatore munizioni giocatore singolo", u"Contador de munición en un jugador", u"Munitieteller voor één speler", u"Ammunitionsräknare för en spelare"}},
    {"MULTIPLAYER AMMO COUNTER", {u"Compteur de munitions en multijoueur", u"Mehrspieler-Munitionsanzeige", u"Contatore munizioni multigiocatore", u"Contador de munición en multijugador", u"Munitieteller in multiplayer", u"Ammunitionsräknare i flerspelarläge"}},
    {"TEXT ONLY", {u"Texte seul", u"Nur Text", u"Solo testo", u"Solo texto", u"Alleen tekst", u"Endast text"}},
    {"FLAT", {u"Plat", u"Flach", u"Piatto", u"Plano", u"Vlak", u"Platt"}},
    {"ORIGINAL", {u"Original", u"Original", u"Originale", u"Original", u"Origineel", u"Original"}},
    {"RED (DEFAULT)", {u"Rouge (par défaut)", u"Rot (Standard)", u"Rosso (predefinito)", u"Rojo (por defecto)", u"Rood (standaard)", u"Röd (standard)"}},
    {"GREEN", {u"Vert", u"Grün", u"Verde", u"Verde", u"Groen", u"Grön"}},
    {"CYAN", {u"Cyan", u"Cyan", u"Ciano", u"Cian", u"Cyaan", u"Cyan"}},
    {"BLUE", {u"Bleu", u"Blau", u"Blu", u"Azul", u"Blauw", u"Blå"}},
    {"YELLOW", {u"Jaune", u"Gelb", u"Giallo", u"Amarillo", u"Geel", u"Gul"}},
    {"ORANGE", {u"Orange", u"Orange", u"Arancione", u"Naranja", u"Oranje", u"Orange"}},
    {"PINK", {u"Rose", u"Rosa", u"Rosa", u"Rosa", u"Roze", u"Rosa"}},
    {"WHITE", {u"Blanc", u"Weiß", u"Bianco", u"Blanco", u"Wit", u"Vit"}},
    {"BLACK", {u"Noir", u"Schwarz", u"Nero", u"Negro", u"Zwart", u"Svart"}},
    {"WHEEL", {u"Cercle", u"Rad", u"Cerchio", u"Círculo", u"Wiel", u"Hjul"}},
    {"LINE", {u"Ligne", u"Linie", u"Linea", u"Línea", u"Lijn", u"Linje"}},
    {"MULTIPLAYER NAME COLOURS", {u"Couleurs des noms en multijoueur", u"Namensfarben im Mehrspieler", u"Colori dei nomi in multigiocatore", u"Colores de nombres en multijugador", u"Naamkleuren in multiplayer", u"Namnfärger i flerspelarläge"}},
    {"TEAM (DEFAULT)", {u"Équipe (par défaut)", u"Team (Standard)", u"Squadra (predefinito)", u"Equipo (por defecto)", u"Team (standaard)", u"Lag (standard)"}},
    {"FRIEND OR ENEMY", {u"Allié ou ennemi", u"Freund oder Feind", u"Alleato o nemico", u"Aliado o enemigo", u"Vriend of vijand", u"Vän eller fiende"}},
    {"MULTIPLAYER RADAR SIZE", {u"Taille du radar en multijoueur", u"Radargröße im Mehrspieler", u"Dimensione radar in multigiocatore", u"Tamaño del radar en multijugador", u"Radargrootte in multiplayer", u"Radarstorlek i flerspelarläge"}},
    {"MULTIPLAYER RADAR STYLE", {u"Style du radar en multijoueur", u"Radarstil im Mehrspieler", u"Stile del radar in multigiocatore", u"Estilo del radar en multijugador", u"Radarstijl in multiplayer", u"Radarstil i flerspelarläge"}},
    {"MULTIPLAYER RADAR COLOUR", {u"Couleur du radar en multijoueur", u"Radarfarbe im Mehrspieler", u"Colore del radar in multigiocatore", u"Color del radar en multijugador", u"Radarkleur in multiplayer", u"Radarfärg i flerspelarläge"}},
    {"ORIGINAL (DEFAULT)", {u"Original (par défaut)", u"Original (Standard)", u"Originale (predefinito)", u"Original (por defecto)", u"Origineel (standaard)", u"Original (standard)"}},
    {"WHITE (DEFAULT)", {u"Blanc (par défaut)", u"Weiß (Standard)", u"Bianco (predefinito)", u"Blanco (por defecto)", u"Wit (standaard)", u"Vit (standard)"}},
    {"MULTIPLAYER RADAR DOTS", {u"Points du radar en multijoueur", u"Radarpunkte im Mehrspieler", u"Punti del radar in multigiocatore", u"Puntos del radar en multijugador", u"Radarstippen in multiplayer", u"Radarpunkter i flerspelarläge"}},
    {"MULTIPLAYER RADAR SIDE", {u"Côté du radar en multijoueur", u"Radarseite im Mehrspieler", u"Lato del radar in multigiocatore", u"Lado del radar en multijugador", u"Radarkant in multiplayer", u"Radarns sida i flerspelarläge"}},
    {"RIGHT (DEFAULT)", {u"Droite (par défaut)", u"Rechts (Standard)", u"Destra (predefinito)", u"Derecha (por defecto)", u"Rechts (standaard)", u"Höger (standard)"}},
    {"LEFT", {u"Gauche", u"Links", u"Sinistra", u"Izquierda", u"Links", u"Vänster"}},
    {"MODERN", {u"Moderne", u"Modern", u"Moderno", u"Moderno", u"Modern", u"Modern"}},
    {"MODERN 1", {u"Moderne 1", u"Modern 1", u"Moderno 1", u"Moderno 1", u"Modern 1", u"Modern 1"}},
    {"MODERN 2", {u"Moderne 2", u"Modern 2", u"Moderno 2", u"Moderno 2", u"Modern 2", u"Modern 2"}},
    {"GOLD", {u"Or", u"Gold", u"Oro", u"Dorado", u"Goud", u"Guld"}},
    {"VERTICAL SYNC", {u"Synchro verticale", u"V-Sync", u"Sincronia verticale", u"Sincronismo vertical", u"Verticale synchronisatie", u"Vertikal synk"}},
    {"HDR OUTPUT", {u"Sortie HDR", u"HDR-Ausgabe", u"Uscita HDR", u"Salida HDR", u"HDR-uitvoer", u"HDR-utgång"}},
    {"MAX FRAME RATE", {u"Images par seconde max.", u"Max. Bildrate", u"Frame rate massimo", u"Fotogramas por segundo máx.", u"Max. framerate", u"Max bildfrekvens"}},
    {"FPS COUNTER", {u"Compteur d'images par seconde", u"FPS-Anzeige", u"Contatore FPS", u"Contador de FPS", u"FPS-teller", u"FPS-räknare"}},
    {"FMV SCALE", {u"Échelle des cinématiques", u"Videoskalierung", u"Scala dei filmati", u"Escala de vídeos", u"Videoschaal", u"Videoskala"}},
    {"COLOUR BLIND MODE", {u"Mode daltonien", u"Farbenblindmodus", u"Modalità daltonici", u"Modo daltónico", u"Kleurenblindmodus", u"Färgblindhetsläge"}},
    {"CONTACT SHADOWS", {u"Ombres de contact", u"Kontaktschatten", u"Ombre di contatto", u"Sombras de contacto", u"Contactschaduwen", u"Kontaktskuggor"}},
    {"SHOT AND EXPLOSION LIGHTS", {u"Lumière des tirs et explosions", u"Licht von Schüssen und Explosionen", u"Luce di spari ed esplosioni", u"Luz de disparos y explosiones", u"Licht van schoten en explosies", u"Ljus från skott och explosioner"}},
    {"DYNAMIC VEHICLE LIGHTING", {u"Éclairage dynamique des véhicules", u"Dynamisches Licht in Fahrzeugmissionen", u"Luci dinamiche dei veicoli", u"Iluminación dinámica de vehículos", u"Dynamisch licht in voertuigmissies", u"Dynamiskt ljus i fordonsuppdrag"}},
    {"BLOOM", {u"Bloom", u"Bloom", u"Bloom", u"Bloom", u"Bloom", u"Bloom"}},
    {"SURFACE EFFECTS", {u"Effets de surface", u"Oberflächeneffekte", u"Effetti delle superfici", u"Efectos de superficies", u"Oppervlakeffecten", u"Yteffekter"}},
    {"SURFACE QUALITY", {u"Qualité des surfaces", u"Oberflächenqualität", u"Qualità delle superfici", u"Calidad de superficies", u"Oppervlakkwaliteit", u"Ytkvalitet"}},
    {"LOW", {u"Basse", u"Niedrig", u"Bassa", u"Baja", u"Laag", u"Låg"}},
    {"HIGH", {u"Haute", u"Hoch", u"Alta", u"Alta", u"Hoog", u"Hög"}},
    {"REFLECTIONS", {u"Reflets", u"Spiegelungen", u"Riflessi", u"Reflejos", u"Reflecties", u"Reflektioner"}},
    {"SCOPES", {u"Lunettes de visée", u"Zielfernrohre", u"Mirini", u"Miras", u"Vizieren", u"Sikten"}},
    {"HEAT HAZE, GOGGLES AND SPACE", {u"Air chaud, lunettes et espace", u"Hitzeflimmern, Brillen und Weltraum", u"Aria tremolante, visori e spazio", u"Aire caliente, gafas y espacio", u"Hete lucht, brillen en ruimte", u"Värmedaller, glasögon och rymd"}},
    {"GADGET SCREENS AND TERMINALS", {u"Écrans des gadgets et terminaux", u"Gadget-Bildschirme und Terminals", u"Schermi dei gadget e terminali", u"Pantallas de gadgets y terminales", u"Gadgetschermen en terminals", u"Prylskärmar och terminaler"}},
    {"MODERN RESULTS AND NOTICES", {u"Résultats et avis modernes", u"Moderne Ergebnisse und Meldungen", u"Risultati e avvisi moderni", u"Resultados y avisos modernos", u"Moderne uitslagen en meldingen", u"Moderna resultat och meddelanden"}},
    {"VEHICLE HUD", {u"Affichage des véhicules", u"Fahrzeug-HUD", u"HUD dei veicoli", u"HUD de vehículos", u"Voertuig-HUD", u"Fordonens HUD"}},
    {"RENDERER", {u"Moteur de rendu", u"Renderer", u"Renderer", u"Renderizador", u"Renderer", u"Renderare"}},
    {"AMBIENT OCCLUSION", {u"Occlusion ambiante", u"Ambient Occlusion", u"Occlusione ambientale", u"Oclusión ambiental", u"Ambient occlusion", u"Ambient occlusion"}},
    {"SCOREBOARD", {u"Tableau des scores", u"Punktetafel", u"Tabellone", u"Marcador", u"Scorebord", u"Poängtavla"}},
    {"CHAT TO ALL", {u"Message à tous", u"Nachricht an alle", u"Messaggio a tutti", u"Mensaje a todos", u"Bericht aan iedereen", u"Meddelande till alla"}},
    {"CHAT TO TEAM", {u"Message à l'équipe", u"Nachricht ans Team", u"Messaggio alla squadra", u"Mensaje al equipo", u"Bericht aan team", u"Meddelande till laget"}},
    {"SUBTITLE SIZE", {u"Taille des sous-titres", u"Untertitelgröße", u"Dimensione sottotitoli", u"Tamaño de subtítulos", u"Grootte ondertiteling", u"Undertexternas storlek"}},
    {"SMALL", {u"Petite", u"Klein", u"Piccola", u"Pequeño", u"Klein", u"Liten"}},
    {"MEDIUM", {u"Moyenne", u"Mittel", u"Media", u"Mediano", u"Middel", u"Medel"}},
    {"LARGE", {u"Grande", u"Groß", u"Grande", u"Grande", u"Groot", u"Stor"}},
    {"TEXT CHAT", {u"Messages écrits", u"Textchat", u"Chat testuale", u"Chat de texto", u"Tekstchat", u"Textchatt"}},
    {"TEAM ONLY", {u"Équipe seulement", u"Nur Team", u"Solo squadra", u"Solo equipo", u"Alleen team", u"Endast laget"}},
    {"KILLS", {u"Victimes", u"Kills", u"Uccisioni", u"Bajas", u"Kills", u"Dödade"}},
    {"BOT", {u"Bot", u"Bot", u"Bot", u"Bot", u"Bot", u"Bot"}},
    {"BOTS", {u"Bots", u"Bots", u"Bot", u"Bots", u"Bots", u"Bottar"}},
    {"PLAYERS", {u"Joueurs", u"Spieler", u"Giocatori", u"Jugadores", u"Spelers", u"Spelare"}},
    {"DEATHS", {u"Morts", u"Tode", u"Morti", u"Muertes", u"Doden", u"Döda"}},
    {"ACCURACY", {u"Précision", u"Genauigkeit", u"Precisione", u"Precisión", u"Nauwkeurigheid", u"Träffsäkerhet"}},
    {"FAVOURITE WEAPON", {u"Arme favorite", u"Lieblingswaffe", u"Arma preferita", u"Arma favorita", u"Favoriete wapen", u"Favoritvapen"}},
    {"LONGEST KILL STREAK", {u"Meilleure série", u"Längste Serie", u"Serie più lunga", u"Mejor racha", u"Langste reeks", u"Längsta svit"}},
    {"FLAGS", {u"Drapeaux", u"Flaggen", u"Bandiere", u"Banderas", u"Vlaggen", u"Flaggor"}},
    {"POINTS", {u"Points", u"Punkte", u"Punti", u"Puntos", u"Punten", u"Poäng"}},
    {"LIVES", {u"Vies", u"Leben", u"Vite", u"Vidas", u"Levens", u"Liv"}},
    {"TARGETS", {u"Cibles", u"Ziele", u"Bersagli", u"Objetivos", u"Doelen", u"Mål"}},
    {"BLUEPRINTS", {u"Plans", u"Baupläne", u"Progetti", u"Planos", u"Blauwdrukken", u"Ritningar"}},
    {"HAS THE FLAG", {u"A le drapeau", u"Hat die Flagge", u"Ha la bandiera", u"Tiene la bandera", u"Heeft de vlag", u"Har flaggan"}},
    {"HAS THE BLUEPRINT", {u"A le plan", u"Hat den Bauplan", u"Ha il progetto", u"Tiene el plano", u"Heeft de blauwdruk", u"Har ritningen"}},
    {"HAS THE KEY", {u"A la clé", u"Hat den Schlüssel", u"Ha la chiave", u"Tiene la llave", u"Heeft de sleutel", u"Har nyckeln"}},
    {"HAS THE CRYSTAL", {u"A le cristal", u"Hat den Kristall", u"Ha il cristallo", u"Tiene el cristal", u"Heeft het kristal", u"Har kristallen"}},
    {"ON THE HILL", {u"Sur la colline", u"Auf dem Hügel", u"Sulla collina", u"En la colina", u"Op de heuvel", u"På kullen"}},
    {"ASSASSIN", {u"Assassin", u"Attentäter", u"Assassino", u"Asesino", u"Moordenaar", u"Lönnmördare"}},
    {"TARGET", {u"Cible", u"Ziel", u"Bersaglio", u"Objetivo", u"Doelwit", u"Måltavla"}},
    {"OUT", {u"Éliminé", u"Ausgeschieden", u"Eliminato", u"Eliminado", u"Uitgeschakeld", u"Utslagen"}},
    {"Flag taken", {u"Drapeau pris", u"Flagge geraubt", u"Bandiera presa", u"Bandera robada", u"Vlag gestolen", u"Flaggan tagen"}},
    {"died", {u"est mort", u"ist gestorben", u"è morto", u"ha muerto", u"is gestorven", u"dog"}},
    {"killed", {u"a tué", u"tötete", u"ha ucciso", u"mató a", u"doodde", u"dödade"}},
    {"took the flag", {u"a pris le drapeau", u"hat die Flagge", u"ha preso la bandiera", u"tomó la bandera", u"pakte de vlag", u"tog flaggan"}},
    {"captured the flag", {u"a capturé le drapeau", u"hat die Flagge erobert", u"ha conquistato la bandiera", u"capturó la bandera", u"veroverde de vlag", u"erövrade flaggan"}},
    {"took the blueprint", {u"a pris le plan", u"hat den Bauplan", u"ha preso il progetto", u"tomó el plano", u"pakte de blauwdruk", u"tog ritningen"}},
    {"delivered the blueprint", {u"a livré le plan", u"hat den Bauplan abgeliefert", u"ha consegnato il progetto", u"entregó el plano", u"leverde de blauwdruk af", u"lämnade ritningen"}},
    {"took the key", {u"a pris la clé", u"hat den Schlüssel", u"ha preso la chiave", u"tomó la llave", u"pakte de sleutel", u"tog nyckeln"}},
    {"used the key", {u"a utilisé la clé", u"hat den Schlüssel benutzt", u"ha usato la chiave", u"usó la llave", u"gebruikte de sleutel", u"använde nyckeln"}},
    {"took the crystal", {u"a pris le cristal", u"hat den Kristall", u"ha preso il cristallo", u"tomó el cristal", u"pakte het kristal", u"tog kristallen"}},
    {"delivered the crystal", {u"a livré le cristal", u"hat den Kristall abgeliefert", u"ha consegnato il cristallo", u"entregó el cristal", u"leverde het kristal af", u"lämnade kristallen"}},
    {"flag returned", {u"drapeau rendu", u"Flagge zurück", u"bandiera riportata", u"bandera devuelta", u"vlag terug", u"flaggan tillbaka"}},
    {"took an uplink", {u"a pris une liaison", u"hat einen Uplink", u"ha preso un uplink", u"tomó un enlace", u"pakte een uplink", u"tog en upplänk"}},
    {"target destroyed", {u"cible détruite", u"Ziel zerstört", u"bersaglio distrutto", u"objetivo destruido", u"doel vernietigd", u"målet förstört"}},
    {"Flag dropped", {u"Drapeau au sol", u"Flagge liegt", u"Bandiera a terra", u"Bandera en el suelo", u"Vlag gevallen", u"Flaggan tappad"}},
    {"Target", {u"Cible", u"Ziel", u"Bersaglio", u"Objetivo", u"Doelwit", u"Mål"}},
    {"Uplinks", {u"Liaisons", u"Uplinks", u"Uplink", u"Enlaces", u"Uplinks", u"Upplänkar"}},
    {"SCORE", {u"Score", u"Punkte", u"Punti", u"Puntos", u"Score", u"Poäng"}},
    {"TEAM", {u"Équipe", u"Team", u"Squadra", u"Equipo", u"Team", u"Lag"}},
    {"ALL", {u"Tous", u"Alle", u"Tutti", u"Todos", u"Iedereen", u"Alla"}},
    {"Message not sent", {u"Message non envoyé", u"Nachricht nicht gesendet", u"Messaggio non inviato", u"Mensaje no enviado", u"Bericht niet verzonden", u"Meddelandet skickades inte"}},
    {"Message not delivered", {u"Message non reçu", u"Nachricht nicht zugestellt", u"Messaggio non consegnato", u"Mensaje no entregado", u"Bericht niet afgeleverd", u"Meddelandet kom inte fram"}},
    {"DAMAGE DIRECTION MARKER", {u"Indicateur de direction des tirs", u"Trefferrichtung anzeigen", u"Indicatore direzione del danno", u"Indicador de dirección del daño", u"Aanduiding schaderichting", u"Markör för skaderiktning"}},
    {"ANTI ALIASING", {u"Anticrénelage", u"Kantenglättung", u"Antialiasing", u"Antialiasing", u"Anti-aliasing", u"Kantutjämning"}},
    {"ANISOTROPIC FILTERING", {u"Filtrage anisotropique", u"Anisotropische Filterung", u"Filtro anisotropico", u"Filtro anisotrópico", u"Anisotrope filtering", u"Anisotropisk filtrering"}},
    {"CHECK FOR UPDATES", {u"Rechercher des mises à jour", u"Nach Updates suchen", u"Cerca aggiornamenti", u"Buscar actualizaciones", u"Zoeken naar updates", u"Sök efter uppdateringar"}},
    {"SKIP INTROS", {u"Passer les intros", u"Intros überspringen", u"Salta introduzione", u"Saltar introducción", u"Intro's overslaan", u"Hoppa över intron"}},
    {"PAUSE ON FOCUS LOSS", {u"Pause en arrière-plan", u"Pause im Hintergrund", u"Pausa in background", u"Pausa en segundo plano", u"Pauzeren op achtergrond", u"Pausa i bakgrunden"}},
    {"LANGUAGE", {u"Langue", u"Sprache", u"Lingua", u"Idioma", u"Taal", u"Språk"}},
    {"AUDIO OUTPUT", {u"Sortie audio", u"Audioausgabe", u"Uscita audio", u"Salida de audio", u"Audio-uitvoer", u"Ljudutgång"}},
    {"3D SOUND", {u"Son 3D", u"3D-Sound", u"Audio 3D", u"Sonido 3D", u"3D-geluid", u"3D-ljud"}},
    {"EXPLOSION SHAKE", {u"Secousse des explosions", u"Erschütterung durch Explosionen", u"Scossa delle esplosioni", u"Sacudida de las explosiones", u"Schudden door explosies", u"Skakning från explosioner"}},
    {"VOLUMETRIC SMOKE", {u"Fumée volumétrique", u"Volumetrischer Rauch", u"Fumo volumetrico", u"Humo volumétrico", u"Volumetrische rook", u"Volymetrisk rök"}},
    {"IMPROVED EXPLOSIONS", {u"Explosions améliorées", u"Verbesserte Explosionen", u"Esplosioni migliorate", u"Explosiones mejoradas", u"Verbeterde explosies", u"Förbättrade explosioner"}},
    {"PLAYER", {u"Joueur", u"Spieler", u"Giocatore", u"Jugador", u"Speler", u"Spelare"}},
    {"HD TEXTURES", {u"Textures HD", u"HD-Texturen", u"Texture HD", u"Texturas HD", u"HD-texturen", u"HD-texturer"}},
    {"TEXTURE REPLACEMENT", {u"Remplacement des textures", u"Texturersetzung", u"Sostituzione delle texture", u"Reemplazo de texturas", u"Texturen vervangen", u"Texturersättning"}},
    {"TEXTURE DUMPING", {u"Extraction des textures", u"Texturextraktion", u"Estrazione delle texture", u"Extracción de texturas", u"Texturen exporteren", u"Texturexport"}},
    {"DUMP FORMAT", {u"Format d'extraction", u"Extraktionsformat", u"Formato di estrazione", u"Formato de extracción", u"Exportformaat", u"Exportformat"}},

    // the game's own settings
    {"AUTO AIM", {u"Visée auto", u"Zielhilfe", u"Mira automatica", u"Apuntado automático", u"Automatisch richten", u"Autosikte"}},
    {"CROSSHAIRS", {u"Réticule", u"Fadenkreuz", u"Mirino", u"Punto de mira", u"Vizier", u"Sikte"}},
    {"EFFECTS VOLUME", {u"Volume des effets", u"Effektlautstärke", u"Volume effetti", u"Volumen de efectos", u"Effectvolume", u"Effektvolym"}},
    {"FLASHING OBJECTS", {u"Objets clignotants", u"Blinkende Objekte", u"Oggetti lampeggianti", u"Objetos parpadeantes", u"Knipperende objecten", u"Blinkande föremål"}},
    {"HUD ALWAYS ON", {u"Interface toujours visible", u"HUD immer an", u"HUD sempre attivo", u"HUD siempre visible", u"HUD altijd aan", u"HUD alltid på"}},
    {"STATIC MANUAL AIM", {u"Visée manuelle fixe", u"Festes manuelles Zielen", u"Mira manuale fissa", u"Apuntado manual fijo", u"Vast handmatig richten", u"Fast manuellt sikte"}},
    {"MANUAL AIM", {u"Visée manuelle", u"Manuelles Zielen", u"Mira manuale", u"Apuntado manual", u"Handmatig richten", u"Manuellt sikte"}},
    {"VOICE VOLUME", {u"Volume des voix", u"Stimmenlautstärke", u"Volume voci", u"Volumen de las voces", u"Stemvolume", u"Röstvolym"}},
    {"MATCH MUSIC VOLUME", {u"Volume de la musique des matchs", u"Musiklautstärke in Matches", u"Volume musica partite", u"Volumen de la música en partidas", u"Muziekvolume in matches", u"Musikvolym i matcher"}},
    {"MUSIC VOLUME", {u"Volume de la musique", u"Musiklautstärke", u"Volume musica", u"Volumen de la música", u"Muziekvolume", u"Musikvolym"}},
    {"SUBTITLES", {u"Sous-titres", u"Untertitel", u"Sottotitoli", u"Subtítulos", u"Ondertiteling", u"Undertexter"}},
    {"VIBRATION", {u"Vibrations", u"Vibration", u"Vibrazione", u"Vibración", u"Trilling", u"Vibration"}},
    {"WEAPON SWAY", {u"Balancement de l'arme", u"Waffenschwanken", u"Oscillazione dell'arma", u"Balanceo del arma", u"Wapenbeweging", u"Vapensvaj"}},
    {"WEAPON AUTO SWITCH", {u"Changement d'arme auto", u"Autom. Waffenwechsel", u"Cambio arma automatico", u"Cambio de arma automático", u"Automatisch wapen wisselen", u"Automatiskt vapenbyte"}},

    // values
    {"FULLSCREEN", {u"Plein écran", u"Vollbild", u"Schermo intero", u"Pantalla completa", u"Volledig scherm", u"Helskärm"}},
    {"WINDOWED", {u"Fenêtré", u"Fenster", u"Finestra", u"Ventana", u"Venster", u"Fönster"}},
    {"BORDERLESS", {u"Fenêtré sans bordure", u"Randloses Fenster", u"Finestra senza bordi", u"Ventana sin bordes", u"Randloos venster", u"Kantlöst fönster"}},
    {"ON", {u"Oui", u"Ein", u"Sì", u"Sí", u"Aan", u"På"}},
    {"OFF", {u"Non", u"Aus", u"No", u"No", u"Uit", u"Av"}},
    {"AFTER", {u"Après", u"Danach", u"Dopo", u"Después", u"Daarna", u"Efter"}},
    {"UNLIMITED", {u"Illimité", u"Unbegrenzt", u"Illimitato", u"Ilimitado", u"Onbeperkt", u"Obegränsad"}},
    {"REFRESH RATE", {u"Fréquence de rafraîchissement", u"Bildwiederholfrequenz", u"Frequenza di aggiornamento", u"Frecuencia de actualización", u"Verversingssnelheid", u"Uppdateringsfrekvens"}},
    {"AUTOMATIC", {u"Automatique", u"Automatisch", u"Automatico", u"Automático", u"Automatisch", u"Automatisk"}},
    {"NOT SUPPORTED", {u"Non pris en charge", u"Nicht unterstützt", u"Non supportato", u"No compatible", u"Niet ondersteund", u"Stöds inte"}},
    {"FILL", {u"Remplir", u"Füllen", u"Riempi", u"Rellenar", u"Vullen", u"Fyll"}},
    {"PROTANOPIA", {u"Protanopie", u"Protanopie", u"Protanopia", u"Protanopía", u"Protanopie", u"Protanopi"}},
    {"DEUTERANOPIA", {u"Deutéranopie", u"Deuteranopie", u"Deuteranopia", u"Deuteranopía", u"Deuteranopie", u"Deuteranopi"}},
    {"TRITANOPIA", {u"Tritanopie", u"Tritanopie", u"Tritanopia", u"Tritanopía", u"Tritanopie", u"Tritanopi"}},
    {"GAME DEFAULT", {u"Par défaut du jeu", u"Spielstandard", u"Predefinito del gioco", u"Predeterminado del juego", u"Standaard van spel", u"Spelets standard"}},
    {"2.0 STEREO", {u"2.0 Stéréo", u"2.0 Stereo", u"2.0 Stereo", u"2.0 Estéreo", u"2.0 Stereo", u"2.0 Stereo"}},
    {"5.1 SURROUND", {u"5.1 Surround", u"5.1 Surround", u"5.1 Surround", u"5.1 Envolvente", u"5.1 Surround", u"5.1 Surround"}},
    {"(DEFAULT)", {u"(par défaut)", u"(Standard)", u"(predefinito)", u"(por defecto)", u"(standaard)", u"(standard)"}},
    {"(RESTART)", {u"(redémarrage)", u"(Neustart)", u"(riavvio)", u"(reinicio)", u"(herstart)", u"(omstart)"}},
    {"(PRIMARY)", {u"(principal)", u"(primär)", u"(principale)", u"(principal)", u"(primair)", u"(primär)"}},
    {"PRIMARY", {u"Principal", u"Primär", u"Principale", u"Principal", u"Primair", u"Primär"}},
    {"(UNPLUGGED)", {u"(débranché)", u"(entfernt)", u"(scollegato)", u"(desconectado)", u"(losgekoppeld)", u"(frånkopplad)"}},
    {"NOT CONNECTED", {u"Non connecté", u"Nicht verbunden", u"Non collegato", u"No conectado", u"Niet verbonden", u"Inte ansluten"}},
    {"ENGLISH", {u"Anglais", u"Englisch", u"Inglese", u"Inglés", u"Engels", u"Engelska"}},
    {"FRENCH", {u"Français", u"Französisch", u"Francese", u"Francés", u"Frans", u"Franska"}},
    {"GERMAN", {u"Allemand", u"Deutsch", u"Tedesco", u"Alemán", u"Duits", u"Tyska"}},
    {"ITALIAN", {u"Italien", u"Italienisch", u"Italiano", u"Italiano", u"Italiaans", u"Italienska"}},
    {"SPANISH", {u"Espagnol", u"Spanisch", u"Spagnolo", u"Español", u"Spaans", u"Spanska"}},
    {"DUTCH", {u"Néerlandais", u"Niederländisch", u"Olandese", u"Neerlandés", u"Nederlands", u"Nederländska"}},
    {"SWEDISH", {u"Suédois", u"Schwedisch", u"Svedese", u"Sueco", u"Zweeds", u"Svenska"}},
    {"HOLD", {u"Maintenir", u"Halten", u"Tieni premuto", u"Mantener", u"Vasthouden", u"Håll"}},
    {"TOGGLE", {u"Basculer", u"Umschalten", u"Alterna", u"Alternar", u"Wisselen", u"Växla"}},

    // MOUSE AND KEYBOARD and CONTROLLER rows
    {"HORIZONTAL SENSITIVITY", {u"Sensibilité horizontale", u"Horizontale Empfindlichkeit", u"Sensibilità orizzontale", u"Sensibilidad horizontal", u"Horizontale gevoeligheid", u"Horisontell känslighet"}},
    {"VERTICAL SENSITIVITY", {u"Sensibilité verticale", u"Vertikale Empfindlichkeit", u"Sensibilità verticale", u"Sensibilidad vertical", u"Verticale gevoeligheid", u"Vertikal känslighet"}},
    {"AIM HORIZONTAL SENSITIVITY", {u"Sensibilité horizontale en visée", u"Horizontale Zielempfindlichkeit", u"Sensibilità orizzontale in mira", u"Sensibilidad horizontal al apuntar", u"Horizontale richtgevoeligheid", u"Horisontell siktkänslighet"}},
    {"AIM VERTICAL SENSITIVITY", {u"Sensibilité verticale en visée", u"Vertikale Zielempfindlichkeit", u"Sensibilità verticale in mira", u"Sensibilidad vertical al apuntar", u"Verticale richtgevoeligheid", u"Vertikal siktkänslighet"}},
    {"INVERT X AXIS", {u"Inverser l'axe X", u"X-Achse umkehren", u"Inverti asse X", u"Invertir eje X", u"X-as omkeren", u"Invertera X-axel"}},
    {"INVERT Y AXIS", {u"Inverser l'axe Y", u"Y-Achse umkehren", u"Inverti asse Y", u"Invertir eje Y", u"Y-as omkeren", u"Invertera Y-axel"}},
    {"DEADZONE", {u"Zone morte", u"Totzone", u"Zona morta", u"Zona muerta", u"Dode zone", u"Dödzon"}},
    {"VIBRATION STRENGTH", {u"Intensité des vibrations", u"Vibrationsstärke", u"Intensità vibrazione", u"Intensidad de la vibración", u"Trillingssterkte", u"Vibrationsstyrka"}},
    {"GYRO AIMING", {u"Visée gyroscopique", u"Gyro-Zielen", u"Mira giroscopica", u"Apuntado con giroscopio", u"Richten met gyroscoop", u"Gyrosikte"}},
    {"GYRO SENSITIVITY", {u"Sensibilité du gyroscope", u"Gyro-Empfindlichkeit", u"Sensibilità del giroscopio", u"Sensibilidad del giroscopio", u"Gyroscoopgevoeligheid", u"Gyrokänslighet"}},
    {"GYRO AXIS", {u"Axe du gyroscope", u"Gyro-Achse", u"Asse del giroscopio", u"Eje del giroscopio", u"Gyroscoopas", u"Gyroaxel"}},
    {"GYRO BUTTON", {u"Bouton du gyroscope", u"Gyro-Taste", u"Pulsante del giroscopio", u"Botón del giroscopio", u"Gyroscoopknop", u"Gyroknapp"}},
    {"GYRO BUTTON MODE", {u"Mode du bouton du gyroscope", u"Gyro-Tastenmodus", u"Modalità pulsante del giroscopio", u"Modo del botón del giroscopio", u"Modus gyroscoopknop", u"Gyroknappsläge"}},
    {"RECENTER BUTTON", {u"Bouton de recentrage", u"Zentrieren-Taste", u"Pulsante di ricentratura", u"Botón de recentrado", u"Centreerknop", u"Centreringsknapp"}},
    {"CALIBRATE GYRO", {u"Calibrer le gyroscope", u"Gyro kalibrieren", u"Calibra il giroscopio", u"Calibrar el giroscopio", u"Gyroscoop kalibreren", u"Kalibrera gyro"}},
    {"KEEP STILL", {u"Ne bougez pas", u"Nicht bewegen", u"Non muovere", u"No lo muevas", u"Stil houden", u"Håll stilla"}},
    {"START", {u"Démarrer", u"Starten", u"Avvia", u"Iniciar", u"Starten", u"Starta"}},
    {"YAW", {u"Lacet", u"Gieren", u"Imbardata", u"Guiñada", u"Gieren", u"Gir"}},
    {"ROLL", {u"Roulis", u"Rollen", u"Rollio", u"Alabeo", u"Rollen", u"Roll"}},
    {"WORLD", {u"Monde", u"Welt", u"Mondo", u"Mundo", u"Wereld", u"Värld"}},
    {"NONE", {u"Aucun", u"Keine", u"Nessuno", u"Ninguno", u"Geen", u"Ingen"}},
    {"TOUCHPAD", {u"Pavé tactile", u"Touchpad", u"Touchpad", u"Panel táctil", u"Touchpad", u"Pekplatta"}},
    {"MISC", {u"Divers", u"Sonstige", u"Varie", u"Varios", u"Overig", u"Övrigt"}},
    {"RIGHT PADDLE", {u"Palette droite", u"Paddle rechts", u"Paletta destra", u"Palanca derecha", u"Rechterpeddel", u"Höger paddel"}},
    {"LEFT PADDLE", {u"Palette gauche", u"Paddle links", u"Paletta sinistra", u"Palanca izquierda", u"Linkerpeddel", u"Vänster paddel"}},
    {"OFF WHILE HELD", {u"Désactivé si maintenu", u"Aus beim Halten", u"Disattivato se tenuto premuto", u"Desactivado al mantener", u"Uit bij vasthouden", u"Av när den hålls"}},
    {"ON WHILE HELD", {u"Activé si maintenu", u"Ein beim Halten", u"Attivato se tenuto premuto", u"Activado al mantener", u"Aan bij vasthouden", u"På när den hålls"}},

    // keyboard and mouse actions
    {"MOVE FORWARD", {u"Avancer", u"Vorwärts bewegen", u"Avanti", u"Avanzar", u"Vooruit", u"Gå framåt"}},
    {"MOVE BACK", {u"Reculer", u"Rückwärts bewegen", u"Indietro", u"Retroceder", u"Achteruit", u"Gå bakåt"}},
    {"STRAFE LEFT", {u"Pas latéral gauche", u"Seitwärts links", u"Passo laterale a sinistra", u"Paso lateral izquierda", u"Zijwaarts links", u"Sidosteg vänster"}},
    {"STRAFE RIGHT", {u"Pas latéral droit", u"Seitwärts rechts", u"Passo laterale a destra", u"Paso lateral derecha", u"Zijwaarts rechts", u"Sidosteg höger"}},
    {"LOOK UP", {u"Regarder en haut", u"Nach oben sehen", u"Guarda in alto", u"Mirar arriba", u"Omhoog kijken", u"Titta upp"}},
    {"LOOK DOWN", {u"Regarder en bas", u"Nach unten sehen", u"Guarda in basso", u"Mirar abajo", u"Omlaag kijken", u"Titta ned"}},
    {"LOOK LEFT", {u"Regarder à gauche", u"Nach links sehen", u"Guarda a sinistra", u"Mirar a la izquierda", u"Naar links kijken", u"Titta vänster"}},
    {"LOOK RIGHT", {u"Regarder à droite", u"Nach rechts sehen", u"Guarda a destra", u"Mirar a la derecha", u"Naar rechts kijken", u"Titta höger"}},
    {"LOOK BACK", {u"Regarder derrière", u"Nach hinten sehen", u"Guarda indietro", u"Mirar atrás", u"Achterom kijken", u"Titta bakåt"}},
    {"FIRE", {u"Tirer", u"Feuern", u"Fuoco", u"Disparar", u"Vuren", u"Skjut"}},
    {"ALT FIRE", {u"Tir secondaire", u"Sekundärfeuer", u"Fuoco alternativo", u"Disparo secundario", u"Alternatief vuur", u"Alternativ eld"}},
    {"RELOAD", {u"Recharger", u"Nachladen", u"Ricarica", u"Recargar", u"Herladen", u"Ladda om"}},
    {"ACTION", {u"Action", u"Aktion", u"Azione", u"Acción", u"Actie", u"Handling"}},
    {"JUMP", {u"Sauter", u"Springen", u"Salta", u"Saltar", u"Springen", u"Hoppa"}},
    {"CROUCH", {u"S'accroupir", u"Ducken", u"Chinati", u"Agacharse", u"Bukken", u"Huka"}},
    {"WALK", {u"Marcher", u"Gehen", u"Cammina", u"Caminar", u"Lopen", u"Gå"}},
    {"ZOOM IN", {u"Zoom avant", u"Heranzoomen", u"Zoom avanti", u"Acercar", u"Inzoomen", u"Zooma in"}},
    {"ZOOM OUT", {u"Zoom arrière", u"Herauszoomen", u"Zoom indietro", u"Alejar", u"Uitzoomen", u"Zooma ut"}},
    {"NEXT WEAPON", {u"Arme suivante", u"Nächste Waffe", u"Arma successiva", u"Arma siguiente", u"Volgend wapen", u"Nästa vapen"}},
    {"PREVIOUS WEAPON", {u"Arme précédente", u"Vorherige Waffe", u"Arma precedente", u"Arma anterior", u"Vorig wapen", u"Föregående vapen"}},
    {"NEXT GADGET", {u"Gadget suivant", u"Nächstes Gadget", u"Gadget successivo", u"Gadget siguiente", u"Volgende gadget", u"Nästa pryl"}},
    {"PREVIOUS GADGET", {u"Gadget précédent", u"Vorheriges Gadget", u"Gadget precedente", u"Gadget anterior", u"Vorige gadget", u"Föregående pryl"}},
    {"USE GADGET", {u"Utiliser le gadget", u"Gadget benutzen", u"Usa gadget", u"Usar gadget", u"Gadget gebruiken", u"Använd pryl"}},
    {"VISION MODE", {u"Mode de vision", u"Sichtmodus", u"Modalità visore", u"Modo de visión", u"Zichtmodus", u"Synläge"}},
    {"RELOAD / ACTION", {u"Recharger / Action", u"Nachladen / Aktion", u"Ricarica / Azione", u"Recargar / Acción", u"Herladen / Actie", u"Ladda om / Handling"}},
    {"CYCLE WEAPON BACK", {u"Changer d'arme (arrière)", u"Waffe wechseln (zurück)", u"Cambia arma (indietro)", u"Cambiar arma (atrás)", u"Wapen wisselen (terug)", u"Byt vapen (bakåt)"}},
    {"CYCLE WEAPON FORWARD", {u"Changer d'arme (avant)", u"Waffe wechseln (vor)", u"Cambia arma (avanti)", u"Cambiar arma (adelante)", u"Wapen wisselen (vooruit)", u"Byt vapen (framåt)"}},
    {"CYCLE GADGET / ZOOM IN", {u"Changer de gadget / zoom avant", u"Gadget wechseln / heranzoomen", u"Cambia gadget / zoom avanti", u"Cambiar gadget / acercar", u"Gadget wisselen / inzoomen", u"Byt pryl / zooma in"}},
    {"CYCLE GADGET / ZOOM OUT", {u"Changer de gadget / zoom arrière", u"Gadget wechseln / herauszoomen", u"Cambia gadget / zoom indietro", u"Cambiar gadget / alejar", u"Gadget wisselen / uitzoomen", u"Byt pryl / zooma ut"}},
    {"PAUSE MENU", {u"Menu pause", u"Pausenmenü", u"Menu di pausa", u"Menú de pausa", u"Pauzemenu", u"Pausmeny"}},
    {"MENU BUTTON", {u"Bouton de menu", u"Menütaste", u"Pulsante menu", u"Botón de menú", u"Menuknop", u"Menyknapp"}},
    {"TOGGLE HUD", {u"Afficher / masquer l'interface", u"HUD ein / aus", u"Mostra / nascondi HUD", u"Mostrar / ocultar HUD", u"HUD aan / uit", u"Visa / dölj HUD"}},
    {"TOGGLE HD TEXTURES",
     {u"Activer / désactiver les textures HD", u"HD-Texturen ein / aus", u"Attiva / disattiva texture HD",
      u"Activar / desactivar texturas HD", u"HD-texturen aan / uit", u"HD-texturer av / på"}},
    {"SETTINGS PANEL", {u"Panneau des paramètres", u"Einstellungsmenü", u"Pannello impostazioni", u"Panel de configuración", u"Instellingenpaneel", u"Inställningspanel"}},
    {"ACCELERATE", {u"Accélérer", u"Beschleunigen", u"Accelera", u"Acelerar", u"Gas geven", u"Gasa"}},
    {"BRAKE / REVERSE", {u"Freiner / marche arrière", u"Bremsen / Rückwärts", u"Frena / Retromarcia", u"Frenar / Marcha atrás", u"Remmen / Achteruit", u"Bromsa / Backa"}},
    {"STEER LEFT", {u"Tourner à gauche", u"Links lenken", u"Sterza a sinistra", u"Girar a la izquierda", u"Links sturen", u"Styr vänster"}},
    {"STEER RIGHT", {u"Tourner à droite", u"Rechts lenken", u"Sterza a destra", u"Girar a la derecha", u"Rechts sturen", u"Styr höger"}},
    {"STEER UP", {u"Diriger vers le haut", u"Nach oben lenken", u"Sterza in alto", u"Dirigir hacia arriba", u"Omhoog sturen", u"Styr uppåt"}},
    {"STEER DOWN", {u"Diriger vers le bas", u"Nach unten lenken", u"Sterza in basso", u"Dirigir hacia abajo", u"Omlaag sturen", u"Styr nedåt"}},
    {"HANDBRAKE", {u"Frein à main", u"Handbremse", u"Freno a mano", u"Freno de mano", u"Handrem", u"Handbroms"}},
    {"CAMERA VIEW", {u"Vue caméra", u"Kameraansicht", u"Visuale", u"Vista de cámara", u"Camerabeeld", u"Kameravy"}},

    // pause menu legends
    {"Select", {u"Sélectionner", u"Auswählen", u"Seleziona", u"Seleccionar", u"Selecteren", u"Välj"}},
    {"Continue", {u"Continuer", u"Weiter", u"Continua", u"Continuar", u"Doorgaan", u"Fortsätt"}},
    {"Change key", {u"Changer la touche", u"Taste ändern", u"Cambia tasto", u"Cambiar tecla", u"Toets wijzigen", u"Byt tangent"}},
    {"PC Weapons", {u"Armes PC", u"PC-Waffen", u"Armi PC", u"Armas de PC", u"Pc-wapens", u"PC-vapen"}},
    {"Custom Weapons", {u"Armes personnalisées", u"Eigene Waffen", u"Armi personalizzate", u"Armas personalizadas", u"Eigen wapens", u"Egna vapen"}},
    {"Gun Game", {u"Jeu d'armes", u"Gun Game", u"Gun Game", u"Juego de armas", u"Gun Game", u"Gun Game"}},
    {"Infection", {u"Infection", u"Infektion", u"Infezione", u"Infección", u"Infectie", u"Infektion"}},
    {"Half start with knives. Whoever they kill joins them. Survive until the time is up.", {u"La moitié commence au couteau. Ceux qu'ils tuent les rejoignent. Survivez jusqu'à la fin du temps.", u"Die Hälfte beginnt mit Messern. Wen sie töten, der schließt sich ihnen an. Überlebe, bis die Zeit abläuft.", u"Metà inizia con il coltello. Chi uccidono si unisce a loro. Sopravvivi fino allo scadere del tempo.", u"La mitad empieza con cuchillo. Quien muere a sus manos se les une. Sobrevive hasta que acabe el tiempo.", u"De helft begint met een mes. Wie ze doden, sluit zich bij hen aan. Overleef tot de tijd om is.", u"Hälften börjar med kniv. Den de dödar ansluter sig till dem. Överlev tills tiden är slut."}},
    {"One in the Chamber", {u"Une balle dans le canon", u"Eine im Lauf", u"Un colpo in canna", u"Una en la recámara", u"Eén in de kamer", u"En i kammaren"}},
    {"One round in the Golden Gun and a knife. Every kill gives you another round. Die and you wait for the next round.", {u"Une balle dans le Pistolet d'or et un couteau. Chaque élimination donne une balle. Mort, vous attendez la manche suivante.", u"Eine Kugel in der Goldenen Pistole und ein Messer. Jeder Abschuss gibt eine Kugel. Wer stirbt, wartet auf die nächste Runde.", u"Un colpo nella Pistola d'oro e un coltello. Ogni uccisione dà un colpo. Chi muore aspetta il turno successivo.", u"Una bala en la Pistola de oro y un cuchillo. Cada baja da otra bala. Si mueres, esperas a la siguiente ronda.", u"Eén kogel in het Gouden Pistool en een mes. Elke kill geeft een kogel. Wie sterft, wacht op de volgende ronde.", u"En kula i den gyllene pistolen och en kniv. Varje dödad fiende ger en kula. Dör du väntar du till nästa runda."}},
    {"Round %d of %d", {u"Manche %d sur %d", u"Runde %d von %d", u"Turno %d di %d", u"Ronda %d de %d", u"Ronde %d van %d", u"Runda %d av %d"}},
    {"Everyone is infected", {u"Tout le monde est infecté", u"Alle sind infiziert", u"Sono tutti infetti", u"Todos están infectados", u"Iedereen is besmet", u"Alla är smittade"}},
    {"The survivors held out", {u"Les survivants ont tenu", u"Die Überlebenden haben durchgehalten", u"I sopravvissuti hanno resistito", u"Los supervivientes resistieron", u"De overlevenden hielden stand", u"De överlevande höll ut"}},
    {"Time is up", {u"Temps écoulé", u"Die Zeit ist um", u"Tempo scaduto", u"Se acabó el tiempo", u"De tijd is om", u"Tiden är slut"}},
    {"Nobody is left", {u"Il ne reste personne", u"Niemand ist übrig", u"Non è rimasto nessuno", u"No queda nadie", u"Er is niemand over", u"Ingen är kvar"}},
    {"is the last one standing", {u"est le dernier debout", u"ist der Letzte, der steht", u"è l'ultimo in piedi", u"es el último en pie", u"staat als laatste overeind", u"är den siste som står"}},
    {"Watching", {u"Vous regardez", u"Du siehst zu:", u"Stai guardando", u"Observando a", u"Je kijkt naar", u"Du tittar på"}},
    {"to switch", {u"pour changer", u"zum Wechseln", u"per cambiare", u"para cambiar", u"om te wisselen", u"för att byta"}},
    {"INFECTED", {u"INFECTÉS", u"INFIZIERT", u"INFETTI", u"INFECTADOS", u"BESMET", u"SMITTADE"}},
    {"SURVIVORS", {u"SURVIVANTS", u"ÜBERLEBENDE", u"SOPRAVVISSUTI", u"SUPERVIVIENTES", u"OVERLEVENDEN", u"ÖVERLEVANDE"}},
    {"Infection has its own weapons.", {u"Ce mode a ses propres armes.", u"Infektion hat seine eigenen Waffen.", u"Infezione ha le sue armi.", u"Este modo tiene sus propias armas.", u"Infectie heeft eigen wapens.", u"Infektion har sina egna vapen."}},
    {"One in the Chamber has its own weapons.", {u"Ce mode a ses propres armes.", u"Eine im Lauf hat seine eigenen Waffen.", u"Un colpo in canna ha le sue armi.", u"Este modo tiene sus propias armas.", u"Eén in de kamer heeft eigen wapens.", u"En i kammaren har sina egna vapen."}},
    {"Every kill gets you the next weapon. Win with the Golden Gun.", {u"Chaque élimination donne l'arme suivante. Gagnez avec le Pistolet d'or.", u"Jeder Abschuss bringt dir die nächste Waffe. Gewinne mit der Goldenen Pistole.", u"Ogni uccisione ti dà l'arma successiva. Vinci con la Pistola d'oro.", u"Cada baja te da el arma siguiente. Gana con la Pistola de oro.", u"Elke kill geeft je het volgende wapen. Win met het Gouden Pistool.", u"Varje dödad fiende ger dig nästa vapen. Vinn med den gyllene pistolen."}},
    {"Every kill gets you the next weapon. Win with the knife.", {u"Chaque élimination donne l'arme suivante. Gagnez avec le couteau.", u"Jeder Abschuss bringt dir die nächste Waffe. Gewinne mit dem Messer.", u"Ogni uccisione ti dà l'arma successiva. Vinci con il coltello.", u"Cada baja te da el arma siguiente. Gana con el cuchillo.", u"Elke kill geeft je het volgende wapen. Win met het mes.", u"Varje dödad fiende ger dig nästa vapen. Vinn med kniven."}},
    {"Gun Game Weapons", {u"Armes de Gun Game", u"Gun-Game-Waffen", u"Armi di Gun Game", u"Armas de Gun Game", u"Gun Game-wapens", u"Gun Game-vapen"}},
    {"RetroWars Gun Game", {u"Gun Game RetroWars", u"RetroWars-Gun-Game", u"Gun Game RetroWars", u"Gun Game RetroWars", u"RetroWars-Gun Game", u"RetroWars Gun Game"}},
    {"Nightfire's weapons from the P99 to the Golden Gun.", {u"Les armes de Nightfire, du P99 au Pistolet d'or.", u"Nightfires Waffen von der P99 bis zur Goldenen Pistole.", u"Le armi di Nightfire, dalla P99 alla Pistola d'oro.", u"Las armas de Nightfire, de la P99 a la Pistola de oro.", u"De wapens van Nightfire, van de P99 tot het Gouden Pistool.", u"Nightfires vapen från P99 till den gyllene pistolen."}},
    {"From the Colt to the AW50F. Win with the knife.", {u"Du Colt à l'AW50F. Gagnez avec le couteau.", u"Vom Colt bis zur AW50F. Gewinne mit dem Messer.", u"Dalla Colt all'AW50F. Vinci con il coltello.", u"De la Colt a la AW50F. Gana con el cuchillo.", u"Van de Colt tot de AW50F. Win met het mes.", u"Från Colt till AW50F. Vinn med kniven."}},
    {"Melee", {u"Corps à corps", u"Nahkampf", u"Corpo a corpo", u"Cuerpo a cuerpo", u"Melee", u"Närstrid"}},
    {"Gun Game has its own weapons.", {u"Ce mode a ses propres armes.", u"Gun Game hat seine eigenen Waffen.", u"Gun Game ha le sue armi.", u"Este modo tiene sus propias armas.", u"Gun Game heeft eigen wapens.", u"Gun Game har sina egna vapen."}},
    {"Starting Weapon", {u"Arme de départ", u"Startwaffe", u"Arma iniziale", u"Arma inicial", u"Beginwapen", u"Startvapen"}},
    {"Weapon 2", {u"Arme 2", u"Waffe 2", u"Arma 2", u"Arma 2", u"Wapen 2", u"Vapen 2"}},
    {"Weapon 3", {u"Arme 3", u"Waffe 3", u"Arma 3", u"Arma 3", u"Wapen 3", u"Vapen 3"}},
    {"Weapon 4", {u"Arme 4", u"Waffe 4", u"Arma 4", u"Arma 4", u"Wapen 4", u"Vapen 4"}},
    {"Weapon 5", {u"Arme 5", u"Waffe 5", u"Arma 5", u"Arma 5", u"Wapen 5", u"Vapen 5"}},
    {"Weapon 6", {u"Arme 6", u"Waffe 6", u"Arma 6", u"Arma 6", u"Wapen 6", u"Vapen 6"}},
    {"The weapon everyone starts with.", {u"L'arme avec laquelle tout le monde commence.", u"Die Waffe, mit der alle beginnen.", u"L'arma con cui tutti iniziano.", u"El arma con la que empiezan todos.", u"Het wapen waarmee iedereen begint.", u"Vapnet som alla börjar med."}},
    {"Weapon Auto Switch", {u"Changer d'arme auto", u"Auto-Waffenwechsel", u"Cambio arma auto", u"Cambio de arma auto", u"Auto wapenwissel", u"Auto vapenbyte"}},
    {"Weapons and Loadout", {u"Armes et équipement", u"Waffen und Ausrüstung", u"Armi ed equipaggiamento", u"Armas y equipamiento", u"Wapens en uitrusting", u"Vapen och utrustning"}},
    {"Choose the weapons of the match and Professional Mode.", {u"Choisissez les armes de la partie et le mode Professionnel.", u"Wähle die Waffen des Spiels und den Profimodus.", u"Scegli le armi della partita e la modalità Professionista.", u"Elige las armas de la partida y el modo Profesional.", u"Kies de wapens van de wedstrijd en de profmodus.", u"Välj matchens vapen och proffsläget."}},
    {"Choose whether a better weapon is drawn when picked up.", {u"Choisissez si une meilleure arme ramassée est dégainée.", u"Wähle, ob eine bessere Waffe beim Aufheben gezogen wird.", u"Scegli se impugnare un'arma migliore quando la raccogli.", u"Elige si se empuña un arma mejor al recogerla.", u"Kies of een beter wapen bij oppakken wordt getrokken.", u"Välj om ett bättre vapen dras när det plockas upp."}},
    {"Radar", {u"Radar", u"Radar", u"Radar", u"Radar", u"Radar", u"Radar"}},
    {"Choose whether the players have a radar in the match.", {u"Choisissez si les joueurs ont un radar pendant la partie.", u"Wähle, ob die Spieler im Match ein Radar haben.", u"Scegli se i giocatori hanno un radar nella partita.", u"Elige si los jugadores tienen radar en la partida.", u"Kies of de spelers een radar hebben in het spel.", u"Välj om spelarna har en radar i matchen."}},
    {"A weapon to find in the level.", {u"Une arme à trouver dans le niveau.", u"Eine Waffe, die im Level zu finden ist.", u"Un'arma da trovare nel livello.", u"Un arma que se encuentra en el nivel.", u"Een wapen dat in het level te vinden is.", u"Ett vapen att hitta på banan."}},
    {"Fight with guns from the PC version.", {u"Combattez avec des armes de la version PC.", u"Kämpfe mit Waffen aus der PC-Version.", u"Combatti con le armi della versione PC.", u"Lucha con armas de la versión de PC.", u"Vecht met wapens uit de pc-versie.", u"Slåss med vapen från PC-versionen."}},
    {"Six weapons of your choice.", {u"Six armes de votre choix.", u"Sechs Waffen deiner Wahl.", u"Sei armi a tua scelta.", u"Seis armas a tu elección.", u"Zes wapens naar keuze.", u"Sex valfria vapen."}},
    {"Custom", {u"Personnalisé", u"Benutzerdefiniert", u"Personalizzato", u"Personalizado", u"Aangepast", u"Anpassad"}},
    {"None", {u"Aucune", u"Keine", u"Nessuna", u"Ninguna", u"Geen", u"Inget"}},
    {"Edit Weapons", {u"Modifier les armes", u"Waffen ändern", u"Modifica armi", u"Editar armas", u"Wapens wijzigen", u"Ändra vapen"}},
    {"Edited", {u"modifié", u"geändert", u"modificato", u"editado", u"gewijzigd", u"ändrad"}},
    {"Restore Original", {u"Rétablir l'original", u"Original wiederherstellen", u"Ripristina originale", u"Restaurar original", u"Origineel herstellen", u"Återställ original"}},
    {"The set you changed, kept until you close the game.", {u"Le lot que vous avez modifié, gardé jusqu'à la fermeture du jeu.", u"Das von dir geänderte Set, bis du das Spiel schließt.", u"Il set che hai modificato, fino alla chiusura del gioco.", u"El conjunto que has cambiado, hasta que cierres el juego.", u"De set die je hebt gewijzigd, tot je het spel sluit.", u"Uppsättningen du ändrat, tills du stänger spelet."}},
    {"Magnum handgun firing .50 rounds. Twice the damage of the .357 model, but only a 7-round clip.", {u"Pistolet Magnum de calibre .50. Deux fois plus de dégâts que le modèle .357, mais un chargeur de 7 balles seulement.", u"Magnum-Pistole im Kaliber .50. Doppelter Schaden des .357-Modells, aber nur 7 Schuss im Magazin.", u"Pistola Magnum calibro .50. Il doppio dei danni del modello .357, ma solo 7 colpi nel caricatore.", u"Pistola Magnum del calibre .50. El doble de daño que el modelo .357, pero solo 7 balas en el cargador.", u"Magnum-pistool met .50-kogels. Twee keer zoveel schade als het .357-model, maar slechts 7 kogels per magazijn.", u"Magnumpistol med kaliber .50. Dubbelt så stor skada som .357-modellen, men bara 7 skott i magasinet."}},
    {"Fully automatic machine pistol with a silencer and a 32-round clip.", {u"Pistolet-mitrailleur entièrement automatique avec silencieux et chargeur de 32 balles.", u"Vollautomatische Maschinenpistole mit Schalldämpfer und 32-Schuss-Magazin.", u"Pistola mitragliatrice completamente automatica con silenziatore e caricatore da 32 colpi.", u"Pistola ametralladora totalmente automática con silenciador y cargador de 32 balas.", u"Volautomatisch machinepistool met geluiddemper en een magazijn van 32 kogels.", u"Helautomatisk kulsprutepistol med ljuddämpare och 32 skott i magasinet."}},
    {"Compact submachine gun with a 50-round magazine. Fully automatic, with a red dot sight.", {u"Pistolet-mitrailleur compact avec chargeur de 50 balles. Entièrement automatique, avec viseur à point rouge.", u"Kompakte Maschinenpistole mit 50-Schuss-Magazin. Vollautomatisch, mit Rotpunktvisier.", u"Mitra compatto con caricatore da 50 colpi. Completamente automatico, con mirino a punto rosso.", u"Subfusil compacto con cargador de 50 balas. Totalmente automático, con mira de punto rojo.", u"Compact machinepistool met een magazijn van 50 kogels. Volautomatisch, met een rodepuntvizier.", u"Kompakt kulsprutepistol med 50 skott i magasinet. Helautomatisk, med rödpunktssikte."}},
    {"Bullpup assault rifle with a 25-round clip. Switch between fully automatic fire and 3-round bursts.", {u"Fusil d'assaut bullpup avec chargeur de 25 balles. Tir automatique ou rafales de 3 balles.", u"Bullpup-Sturmgewehr mit 25-Schuss-Magazin. Wechselt zwischen Dauerfeuer und 3-Schuss-Salven.", u"Fucile d'assalto bullpup con caricatore da 25 colpi. Fuoco automatico o raffiche da 3 colpi.", u"Fusil de asalto bullpup con cargador de 25 balas. Fuego automático o ráfagas de 3 balas.", u"Bullpup-aanvalsgeweer met een magazijn van 25 kogels. Schakel tussen automatisch vuur en salvo's van 3.", u"Bullpup-automatkarbin med 25 skott i magasinet. Växla mellan helautomatisk eld och salvor om 3 skott."}},
    {"Rotary machine gun fed by a 100-round box. Devastating sustained fire, but slow to reload.", {u"Mitrailleuse rotative alimentée par une boîte de 100 balles. Tir continu dévastateur, mais rechargement lent.", u"Rotierendes Maschinengewehr mit 100-Schuss-Kasten. Verheerendes Dauerfeuer, aber langsames Nachladen.", u"Mitragliatrice rotante con cassetta da 100 colpi. Fuoco continuo devastante, ma ricarica lenta.", u"Ametralladora rotativa con caja de 100 balas. Fuego continuo devastador, pero recarga lenta.", u"Roterend machinegeweer met een kist van 100 kogels. Verwoestend aanhoudend vuur, maar traag herladen.", u"Roterande kulspruta med låda för 100 skott. Förödande ihållande eld, men långsam omladdning."}},
    {"Semi-automatic .45 pistol with a 7-round clip. Accurate, and hits harder than most sidearms.", {u"Pistolet semi-automatique .45 avec chargeur de 7 balles. Précis et plus puissant que la plupart des armes de poing.", u"Halbautomatische .45er-Pistole mit 7-Schuss-Magazin. Präzise und stärker als die meisten Pistolen.", u"Pistola semiautomatica calibro .45 con caricatore da 7 colpi. Precisa e più potente di molte pistole.", u"Pistola semiautomática del .45 con cargador de 7 balas. Precisa y más potente que la mayoría.", u"Halfautomatisch .45-pistool met een magazijn van 7 kogels. Nauwkeurig en krachtiger dan de meeste pistolen.", u"Halvautomatisk .45-pistol med 7 skott i magasinet. Träffsäker och kraftigare än de flesta pistoler."}},
    {"Submachine gun with a 30-round clip. Fully automatic and steady at close and medium range.", {u"Pistolet-mitrailleur avec chargeur de 30 balles. Entièrement automatique et stable à courte et moyenne portée.", u"Maschinenpistole mit 30-Schuss-Magazin. Vollautomatisch und ruhig auf kurze und mittlere Distanz.", u"Mitra con caricatore da 30 colpi. Completamente automatico e stabile a corto e medio raggio.", u"Subfusil con cargador de 30 balas. Totalmente automático y estable a corta y media distancia.", u"Machinepistool met een magazijn van 30 kogels. Volautomatisch en stabiel op korte en middellange afstand.", u"Kulsprutepistol med 30 skott i magasinet. Helautomatisk och stadig på kort och medellångt håll."}},
    {"Compact submachine gun with a 40-round clip and a very high rate of fire.", {u"Pistolet-mitrailleur compact avec chargeur de 40 balles et cadence de tir très élevée.", u"Kompakte Maschinenpistole mit 40-Schuss-Magazin und sehr hoher Feuerrate.", u"Mitra compatto con caricatore da 40 colpi e cadenza di fuoco molto elevata.", u"Subfusil compacto con cargador de 40 balas y una cadencia de tiro muy alta.", u"Compact machinepistool met een magazijn van 40 kogels en een zeer hoge vuursnelheid.", u"Kompakt kulsprutepistol med 40 skott i magasinet och mycket hög eldhastighet."}},
    {"Small machine pistol with a 30-round clip. Fires very fast, but is best kept to close range.", {u"Petit pistolet-mitrailleur avec chargeur de 30 balles. Tir très rapide, à réserver à courte portée.", u"Kleine Maschinenpistole mit 30-Schuss-Magazin. Feuert sehr schnell, am besten auf kurze Distanz.", u"Piccola pistola mitragliatrice con caricatore da 30 colpi. Spara molto rapidamente, ideale a corto raggio.", u"Pequeña pistola ametralladora con cargador de 30 balas. Dispara muy rápido, ideal a corta distancia.", u"Klein machinepistool met een magazijn van 30 kogels. Vuurt zeer snel, het best op korte afstand.", u"Liten kulsprutepistol med 30 skott i magasinet. Skjuter mycket snabbt, bäst på kort håll."}},
    {"Rugged assault rifle with a 30-round clip. The hardest hitting of the automatic rifles, but slower to fire.", {u"Fusil d'assaut robuste avec chargeur de 30 balles. Le plus puissant des fusils automatiques, mais plus lent.", u"Robustes Sturmgewehr mit 30-Schuss-Magazin. Das stärkste der automatischen Gewehre, feuert aber langsamer.", u"Robusto fucile d'assalto con caricatore da 30 colpi. Il più potente dei fucili automatici, ma più lento.", u"Robusto fusil de asalto con cargador de 30 balas. El más potente de los fusiles automáticos, pero más lento.", u"Robuust aanvalsgeweer met een magazijn van 30 kogels. Het krachtigste automatische geweer, maar vuurt trager.", u"Robust automatkarbin med 30 skott i magasinet. Den kraftigaste av automatkarbinerna, men skjuter långsammare."}},
    {"Accurate assault rifle with a 30-round clip. Fully automatic and easy to keep on target.", {u"Fusil d'assaut précis avec chargeur de 30 balles. Entièrement automatique et facile à garder sur la cible.", u"Präzises Sturmgewehr mit 30-Schuss-Magazin. Vollautomatisch und leicht im Ziel zu halten.", u"Fucile d'assalto preciso con caricatore da 30 colpi. Completamente automatico e facile da tenere sul bersaglio.", u"Fusil de asalto preciso con cargador de 30 balas. Totalmente automático y fácil de mantener en el blanco.", u"Nauwkeurig aanvalsgeweer met een magazijn van 30 kogels. Volautomatisch en makkelijk op het doel te houden.", u"Träffsäker automatkarbin med 30 skott i magasinet. Helautomatisk och lätt att hålla på målet."}},
    {"Short assault rifle with a 30-round clip. A light, fast-firing weapon for tight spaces.", {u"Fusil d'assaut court avec chargeur de 30 balles. Une arme légère et rapide pour les espaces étroits.", u"Kurzes Sturmgewehr mit 30-Schuss-Magazin. Eine leichte, schnell feuernde Waffe für enge Räume.", u"Fucile d'assalto corto con caricatore da 30 colpi. Un'arma leggera e rapida per spazi stretti.", u"Fusil de asalto corto con cargador de 30 balas. Un arma ligera y rápida para espacios estrechos.", u"Kort aanvalsgeweer met een magazijn van 30 kogels. Een licht, snelvurend wapen voor krappe ruimtes.", u"Kort automatkarbin med 30 skott i magasinet. Ett lätt, snabbskjutande vapen för trånga utrymmen."}},
    {"Bullpup assault rifle with a 30-round clip and a 3x scope. Fully automatic.", {u"Fusil d'assaut bullpup avec chargeur de 30 balles et lunette 3x. Entièrement automatique.", u"Bullpup-Sturmgewehr mit 30-Schuss-Magazin und 3x-Zielfernrohr. Vollautomatisch.", u"Fucile d'assalto bullpup con caricatore da 30 colpi e mirino 3x. Completamente automatico.", u"Fusil de asalto bullpup con cargador de 30 balas y mira de 3x. Totalmente automático.", u"Bullpup-aanvalsgeweer met een magazijn van 30 kogels en een 3x-vizier. Volautomatisch.", u"Bullpup-automatkarbin med 30 skott i magasinet och 3x-kikarsikte. Helautomatisk."}},
    {"Bullpup assault rifle with a 30-round clip and a 4x scope. The most accurate of the automatic rifles.", {u"Fusil d'assaut bullpup avec chargeur de 30 balles et lunette 4x. Le plus précis des fusils automatiques.", u"Bullpup-Sturmgewehr mit 30-Schuss-Magazin und 4x-Zielfernrohr. Das präziseste der automatischen Gewehre.", u"Fucile d'assalto bullpup con caricatore da 30 colpi e mirino 4x. Il più preciso dei fucili automatici.", u"Fusil de asalto bullpup con cargador de 30 balas y mira de 4x. El más preciso de los fusiles automáticos.", u"Bullpup-aanvalsgeweer met een magazijn van 30 kogels en een 4x-vizier. Het nauwkeurigste automatische geweer.", u"Bullpup-automatkarbin med 30 skott i magasinet och 4x-kikarsikte. Den mest träffsäkra av automatkarbinerna."}},
    {"Compact bullpup assault rifle with a 30-round clip and a 2x red dot sight.", {u"Fusil d'assaut bullpup compact avec chargeur de 30 balles et viseur à point rouge 2x.", u"Kompaktes Bullpup-Sturmgewehr mit 30-Schuss-Magazin und 2x-Rotpunktvisier.", u"Fucile d'assalto bullpup compatto con caricatore da 30 colpi e mirino a punto rosso 2x.", u"Fusil de asalto bullpup compacto con cargador de 30 balas y mira de punto rojo de 2x.", u"Compact bullpup-aanvalsgeweer met een magazijn van 30 kogels en een 2x-rodepuntvizier.", u"Kompakt bullpup-automatkarbin med 30 skott i magasinet och 2x-rödpunktssikte."}},
    {"Light machine gun fed by a 100-round box. Heavy sustained fire, but wide spread and slow to reload.", {u"Mitrailleuse légère alimentée par une boîte de 100 balles. Tir continu puissant, mais dispersé et lent à recharger.", u"Leichtes Maschinengewehr mit 100-Schuss-Kasten. Starkes Dauerfeuer, aber große Streuung und langsames Nachladen.", u"Mitragliatrice leggera con cassetta da 100 colpi. Fuoco continuo intenso, ma disperso e lento da ricaricare.", u"Ametralladora ligera con caja de 100 balas. Fuego continuo intenso, pero disperso y de recarga lenta.", u"Licht machinegeweer met een kist van 100 kogels. Zwaar aanhoudend vuur, maar veel spreiding en traag herladen.", u"Lätt kulspruta med låda för 100 skott. Tung ihållande eld, men stor spridning och långsam omladdning."}},
    {"Pump-action shotgun holding 8 shells, loaded one by one. Devastating up close.", {u"Fusil à pompe de 8 cartouches, chargées une par une. Dévastateur de près.", u"Pumpgun mit 8 Patronen, die einzeln geladen werden. Verheerend aus der Nähe.", u"Fucile a pompa da 8 cartucce, caricate una alla volta. Devastante da vicino.", u"Escopeta de corredera con 8 cartuchos que se cargan uno a uno. Devastadora de cerca.", u"Pompgeweer met 8 patronen, een voor een geladen. Verwoestend van dichtbij.", u"Pumphagelgevär med 8 patroner som laddas en i taget. Förödande på nära håll."}},
    {"Semi-automatic sniper rifle with a 10-round clip and a 7x scope. Quick follow-up shots.", {u"Fusil de précision semi-automatique avec chargeur de 10 balles et lunette 7x. Tirs enchaînés rapidement.", u"Halbautomatisches Scharfschützengewehr mit 10-Schuss-Magazin und 7x-Zielfernrohr. Schnelle Folgeschüsse.", u"Fucile di precisione semiautomatico con caricatore da 10 colpi e mirino 7x. Colpi successivi rapidi.", u"Fusil de francotirador semiautomático con cargador de 10 balas y mira de 7x. Disparos seguidos rápidos.", u"Halfautomatisch scherpschuttersgeweer met een magazijn van 10 kogels en een 7x-vizier. Snelle vervolgschoten.", u"Halvautomatiskt prickskyttegevär med 10 skott i magasinet och 7x-kikarsikte. Snabba följdskott."}},
    {"Heavy .50 sniper rifle with a 5-round clip and a 12x scope. Its explosive rounds burst where they hit.", {u"Fusil de précision lourd .50 avec chargeur de 5 balles et lunette 12x. Ses balles explosives éclatent à l'impact.", u"Schweres .50er-Scharfschützengewehr mit 5-Schuss-Magazin und 12x-Zielfernrohr. Die Explosivgeschosse platzen beim Einschlag.", u"Fucile di precisione pesante calibro .50 con caricatore da 5 colpi e mirino 12x. I proiettili esplosivi scoppiano all'impatto.", u"Fusil de francotirador pesado del .50 con cargador de 5 balas y mira de 12x. Sus balas explosivas estallan al impactar.", u"Zwaar .50-scherpschuttersgeweer met een magazijn van 5 kogels en een 12x-vizier. De explosieve kogels barsten bij inslag.", u"Tungt .50-prickskyttegevär med 5 skott i magasinet och 12x-kikarsikte. De explosiva kulorna spränger där de träffar."}},
    {"Shoulder-fired rocket launcher with a 4x scope. One fast rocket, then a slow reload.", {u"Lance-roquettes d'épaule avec lunette 4x. Une roquette rapide, puis un rechargement lent.", u"Schultergestützter Raketenwerfer mit 4x-Zielfernrohr. Eine schnelle Rakete, dann langsames Nachladen.", u"Lanciarazzi da spalla con mirino 4x. Un razzo veloce, poi una ricarica lenta.", u"Lanzacohetes de hombro con mira de 4x. Un cohete rápido y después una recarga lenta.", u"Raketwerper voor op de schouder met een 4x-vizier. Eén snelle raket, daarna traag herladen.", u"Axelburet raketgevär med 4x-kikarsikte. En snabb raket, sedan långsam omladdning."}},
    {"RetroWars Set 1", {u"RetroWars : armes 1", u"RetroWars-Set 1", u"RetroWars: set 1", u"RetroWars: grupo 1", u"RetroWars-set 1", u"RetroWars-set 1"}},
    {"RetroWars Set 2", {u"RetroWars : armes 2", u"RetroWars-Set 2", u"RetroWars: set 2", u"RetroWars: grupo 2", u"RetroWars-set 2", u"RetroWars-set 2"}},
    {"RetroWars Set 3", {u"RetroWars : armes 3", u"RetroWars-Set 3", u"RetroWars: set 3", u"RetroWars: grupo 3", u"RetroWars-set 3", u"RetroWars-set 3"}},
    {"RetroWars Set 4", {u"RetroWars : armes 4", u"RetroWars-Set 4", u"RetroWars: set 4", u"RetroWars: grupo 4", u"RetroWars-set 4", u"RetroWars-set 4"}},
    {"Colt, MP7, G36C, TAR-21, Frag Grenade, Dragunov SVD", {u"Colt, MP7, G36C, TAR-21, grenade à fragmentation, Dragunov SVD", u"Colt, MP7, G36C, TAR-21, Splittergranate, Dragunov SVD", u"Colt, MP7, G36C, TAR-21, granata a frammentazione, Dragunov SVD", u"Colt, MP7, G36C, TAR-21, granada de fragmentación, Dragunov SVD", u"Colt, MP7, G36C, TAR-21, fragmentatiegranaat, Dragunov SVD", u"Colt, MP7, G36C, TAR-21, splittergranat, Dragunov SVD"}},
    {"Desert Eagle .50, P90, FAMAS, M249, Stun Grenade, Tactical Sniper Rifle", {u"Desert Eagle .50, P90, FAMAS, M249, grenade assommante, fusil de précision tactique", u"Desert Eagle .50, P90, FAMAS, M249, Blendgranate, taktisches Scharfschützengewehr", u"Desert Eagle .50, P90, FAMAS, M249, granata stordente, fucile di precisione tattico", u"Desert Eagle .50, P90, FAMAS, M249, granada aturdidora, fusil de francotirador táctico", u"Desert Eagle .50, P90, FAMAS, M249, verdovingsgranaat, tactisch scherpschuttersgeweer", u"Desert Eagle .50, P90, FAMAS, M249, chockgranat, taktiskt prickskyttegevär"}},
    {"Change button", {u"Changer le bouton", u"Taste ändern", u"Cambia pulsante", u"Cambiar botón", u"Knop wijzigen", u"Byt knapp"}},
    {"Change", {u"Modifier", u"Ändern", u"Cambia", u"Cambiar", u"Wijzigen", u"Ändra"}},
    {"Scroll", {u"Défiler", u"Blättern", u"Scorri", u"Desplazar", u"Scrollen", u"Bläddra"}},
    {"MISSION PISTOL", {u"Pistolet en mission", u"Pistole in Missionen", u"Pistola in missione", u"Pistola en las misiones", u"Pistool in missies", u"Pistol i uppdrag"}},
    {"WEAPON MODELS", {u"Modèles des armes", u"Waffenmodelle", u"Modelli delle armi", u"Modelos de armas", u"Wapenmodellen", u"Vapenmodeller"}},
    {"P99 MODEL", {u"Modèle du P99", u"P99-Modell", u"Modello della P99", u"Modelo de la P99", u"P99-model", u"P99-modell"}},
    {"LASER WATCH BLINDS ENEMIES", {u"La montre laser aveugle les ennemis", u"Laseruhr blendet Gegner", u"L'orologio laser acceca i nemici", u"El reloj láser ciega a los enemigos", u"Laserhorloge verblindt vijanden", u"Laserklockan bländar fiender"}},
    {"LAST UPGRADE (DEFAULT)", {u"Dernière amélioration (par défaut)", u"Letztes Upgrade (Standard)", u"Ultimo potenziamento (predefinito)", u"Última mejora (por defecto)", u"Laatste upgrade (standaard)", u"Senaste uppgraderingen (standard)"}},
    {"GOLD PPK", {u"PPK en or", u"Goldene PPK", u"PPK d'oro", u"PPK de oro", u"Gouden PPK", u"Guld-PPK"}},
    {"GOLD P99", {u"P99 en or", u"Goldene P99", u"P99 d'oro", u"P99 de oro", u"Gouden P99", u"Guld-P99"}},
    // playing over the local network and online
    {"LAN and online", {u"LAN et en ligne", u"LAN und online", u"LAN e online", u"LAN y en línea", u"LAN en online", u"LAN och online"}},
    {"Host a game", {u"Héberger une partie", u"Spiel hosten", u"Ospita una partita", u"Crear una partida", u"Een spel hosten", u"Starta ett spel"}},
    {"Active games", {u"Parties en cours", u"Offene Spiele", u"Partite attive", u"Partidas activas", u"Actieve spellen", u"Aktiva spel"}},
    {"Map", {u"Carte", u"Karte", u"Mappa", u"Mapa", u"Map", u"Bana"}},
    {"Players", {u"Joueurs", u"Spieler", u"Giocatori", u"Jugadores", u"Spelers", u"Spelare"}},
    {"Who can join", {u"Qui peut rejoindre", u"Wer beitreten kann", u"Chi può unirsi", u"Quién puede unirse", u"Wie kan meedoen", u"Vem som får gå med"}},
    {"Everyone online", {u"Tous en ligne", u"Alle online", u"Tutti online", u"Todos en línea", u"Iedereen online", u"Alla online"}},
    {"Friends with a code", {u"Amis avec un code", u"Freunde mit Code", u"Amici con un codice", u"Amigos con código", u"Vrienden met een code", u"Vänner med kod"}},
    {"This network", {u"Ce réseau", u"Dieses Netzwerk", u"Questa rete", u"Esta red", u"Dit netwerk", u"Det här nätverket"}},
    {"Everyone online finds your game in this list.", {u"Tous trouvent votre partie dans cette liste.", u"Alle online finden dein Spiel in dieser Liste.", u"Tutti trovano la tua partita in questo elenco.", u"Todos ven tu partida en esta lista.", u"Iedereen online vindt je spel in deze lijst.", u"Alla online hittar ditt spel i listan."}},
    {"Only players you give the code to can join.", {u"Seuls les joueurs à qui vous donnez le code peuvent rejoindre.", u"Nur wer von dir den Code bekommt, kann beitreten.", u"Può unirsi solo chi riceve il codice da te.", u"Solo pueden unirse quienes reciban tu código.", u"Alleen wie jij de code geeft kan meedoen.", u"Bara de du ger koden till kan gå med."}},
    {"Only PCs on this network can join.", {u"Seuls les PC de ce réseau peuvent rejoindre.", u"Nur PCs in diesem Netzwerk können beitreten.", u"Possono unirsi solo i PC di questa rete.", u"Solo pueden unirse los PC de esta red.", u"Alleen pc's op dit netwerk kunnen meedoen.", u"Bara datorer på nätverket kan gå med."}},
    {"Type the eight letters that the host gave you.", {u"Tapez les huit lettres données par l'hôte.", u"Gib die acht Buchstaben ein, die du vom Host hast.", u"Digita le otto lettere ricevute dall'host.", u"Escribe las ocho letras que te dio el anfitrión.", u"Typ de acht letters die je van de host kreeg.", u"Skriv de åtta bokstäverna du fick av värden."}},
    {"No games yet.", {u"Aucune partie pour l'instant.", u"Noch keine Spiele.", u"Ancora nessuna partita.", u"Aún no hay partidas.", u"Nog geen spellen.", u"Inga spel ännu."}},
    {"Host your own and others will find it here.", {u"Hébergez la vôtre, d'autres la trouveront ici.", u"Hoste eines, andere finden es hier.", u"Ospita la tua: altri la troveranno qui.", u"Crea la tuya y otros la encontrarán aquí.", u"Host er zelf een, anderen vinden het hier.", u"Starta ett eget, så hittar andra det här."}},
    {"Looking for games...", {u"Recherche de parties...", u"Suche nach Spielen...", u"Ricerca di partite...", u"Buscando partidas...", u"Spellen zoeken...", u"Söker efter spel..."}},
    {"Full", {u"Complète", u"Voll", u"Al completo", u"Llena", u"Vol", u"Fullt"}},
    {"Match under way", {u"Match en cours", u"Match läuft", u"Partita in corso", u"Partida en curso", u"Match is bezig", u"Matchen pågår"}},
    {"In the lobby", {u"Dans le salon", u"In der Lobby", u"Nella lobby", u"En la sala", u"In de lobby", u"I lobbyn"}},
    {"Not chosen yet", {u"Pas encore choisie", u"Noch nicht gewählt", u"Non ancora scelta", u"Aún sin elegir", u"Nog niet gekozen", u"Inte vald än"}},
    {"You have it", {u"Vous l'avez", u"Du hast sie", u"Li hai", u"Lo tienes", u"Je hebt het", u"Du har det"}},
    {"This game is on your network.", {u"Cette partie est sur votre réseau.", u"Dieses Spiel ist in deinem Netzwerk.", u"Questa partita è sulla tua rete.", u"Esta partida está en tu red.", u"Dit spel is op je netwerk.", u"Spelet finns på ditt nätverk."}},
    {"IP addresses stay hidden in these games, which can add lag.", {u"Les adresses IP y restent cachées, ce qui peut faire ramer le jeu.", u"IP-Adressen bleiben hier verborgen, was mehr Lag geben kann.", u"Qui gli IP restano nascosti, ma può esserci più lag.", u"Aquí las direcciones IP quedan ocultas, y puede haber más lag.", u"IP-adressen blijven hier verborgen, wat vertraging kan geven.", u"IP-adresser förblir dolda här, vilket kan ge mer lagg."}},
    {"This game is online.", {u"Cette partie est en ligne.", u"Dieses Spiel ist online.", u"Questa partita è online.", u"Esta partida es en línea.", u"Dit spel is online.", u"Spelet är online."}},
    {"Join with a code", {u"Rejoindre avec un code", u"Mit Code beitreten", u"Unisciti con un codice", u"Unirse con un código", u"Meedoen met een code", u"Gå med via kod"}},
    {"Obfuscate my IP", {u"Masquer mon adresse IP", u"Meine IP-Adresse verbergen", u"Nascondi il mio indirizzo IP", u"Ocultar mi dirección IP", u"Mijn IP-adres verbergen", u"Dölj min IP-adress"}},
    {"Adds lag", {u"Ajoute du lag", u"Mehr Lag", u"Aumenta il lag", u"Añade lag", u"Geeft vertraging", u"Ger mer lagg"}},
    {"Warning: this can make your online games lag.", {u"Attention : vos parties en ligne peuvent ramer.", u"Achtung: Deine Online-Spiele können dadurch laggen.", u"Attenzione: le partite online possono avere lag.", u"Atención: tus partidas en línea pueden tener lag.", u"Let op: je online spellen kunnen hierdoor haperen.", u"Varning: dina onlinespel kan börja lagga."}},
    {"Other players do not see your IP address. Turn it off to play better.", {u"Votre adresse IP est cachée. Désactivez-le pour mieux jouer.", u"Deine IP-Adresse ist verborgen. Ohne spielt es sich besser.", u"Il tuo indirizzo IP è nascosto. Disattivalo per giocare meglio.", u"Tu dirección IP está oculta. Desactívalo para jugar mejor.", u"Je IP-adres is verborgen. Zet het uit om beter te spelen.", u"Din IP-adress är dold. Stäng av det för bättre spel."}},
    {"Players with the same setting see your IP address.", {u"Les joueurs ayant le même réglage voient votre adresse IP.", u"Spieler mit derselben Einstellung sehen deine IP-Adresse.", u"I giocatori con la stessa impostazione vedono il tuo indirizzo IP.", u"Los jugadores con el mismo ajuste ven tu dirección IP.", u"Spelers met dezelfde instelling zien je IP-adres.", u"Spelare med samma inställning ser din IP-adress."}},
    {"Less lag if they have it off too. Play with people you trust.", {u"Moins de lag s'ils l'ont aussi désactivé. Jouez entre amis.", u"Weniger Lag, wenn sie es auch aus haben. Spiele mit Vertrauten.", u"Meno lag se anche loro l'hanno disattivato. Gioca con amici.", u"Menos lag si ellos también lo desactivan. Juega con amigos.", u"Minder vertraging als zij het ook uit hebben. Speel met vrienden.", u"Mindre lagg om de också har det av. Spela med vänner."}},
    {"PC and RetroWars", {u"PC et RetroWars", u"PC und RetroWars", u"PC e RetroWars", u"PC y RetroWars", u"Pc en RetroWars", u"PC och RetroWars"}},
    {"Extra content", {u"Contenu en plus", u"Zusatzinhalte", u"Contenuti extra", u"Contenido extra", u"Extra inhoud", u"Extrainnehåll"}},
    {"No extra content", {u"Sans contenu en plus", u"Ohne Zusatzinhalte", u"Senza extra", u"Sin contenido extra", u"Geen extra inhoud", u"Inget extra"}},
    {"PC content", {u"Contenu PC", u"PC-Inhalte", u"Contenuti PC", u"Contenido de PC", u"Pc-inhoud", u"PC-innehåll"}},
    {"RetroWars content", {u"Contenu RetroWars", u"RetroWars-Inhalte", u"Contenuti RetroWars", u"Contenido RetroWars", u"RetroWars-inhoud", u"RetroWars-innehåll"}},
    {"PC content missing", {u"Contenu PC absent", u"PC-Inhalte fehlen", u"Mancano quelli PC", u"Falta el de PC", u"Pc-inhoud ontbreekt", u"PC-innehåll saknas"}},
    {"RetroWars missing", {u"RetroWars absent", u"RetroWars fehlt", u"Manca RetroWars", u"Falta RetroWars", u"RetroWars ontbreekt", u"RetroWars saknas"}},
    {"Another version", {u"Autre version", u"Andere Version", u"Altra versione", u"Otra versión", u"Andere versie", u"Annan version"}},
    {"This game uses PC and RetroWars content that is not installed here.", {u"Cette partie utilise du contenu PC et RetroWars non installé ici.", u"Dieses Spiel nutzt PC- und RetroWars-Inhalte, die hier nicht installiert sind.", u"Questa partita usa contenuti PC e RetroWars non installati qui.", u"Esta partida usa contenido de PC y RetroWars que no está instalado aquí.", u"Dit spel gebruikt pc- en RetroWars-inhoud die hier niet is geïnstalleerd.", u"Spelet använder PC- och RetroWars-innehåll som inte är installerat här."}},
    {"This game uses RetroWars content that is not installed here.", {u"Cette partie utilise du contenu RetroWars non installé ici.", u"Dieses Spiel nutzt RetroWars-Inhalte, die hier nicht installiert sind.", u"Questa partita usa contenuti RetroWars non installati qui.", u"Esta partida usa contenido de RetroWars que no está instalado aquí.", u"Dit spel gebruikt RetroWars-inhoud die hier niet is geïnstalleerd.", u"Spelet använder RetroWars-innehåll som inte är installerat här."}},
    {"The host has chosen a map that is not installed here.", {u"L'hôte a choisi une carte non installée ici.", u"Der Host hat eine Karte gewählt, die hier nicht installiert ist.", u"L'host ha scelto una mappa non installata qui.", u"El anfitrión ha elegido un mapa que no está instalado aquí.", u"De host heeft een map gekozen die hier niet is geïnstalleerd.", u"Värden har valt en bana som inte är installerad här."}},
    {"You can join when another map is chosen.", {u"Vous pourrez rejoindre quand une autre carte sera choisie.", u"Du kannst beitreten, sobald eine andere Karte gewählt ist.", u"Potrai unirti quando verrà scelta un'altra mappa.", u"Podrás unirte cuando se elija otro mapa.", u"Je kunt meedoen als er een andere map is gekozen.", u"Du kan gå med när en annan bana är vald."}},
    {"Map missing", {u"Carte manquante", u"Karte fehlt", u"Mappa mancante", u"Falta el mapa", u"Map ontbreekt", u"Bana saknas"}},
    {"To join, install it, or ask the host to leave it out.", {u"Installez-le, ou demandez à l'hôte de s'en passer.", u"Installiere sie oder bitte den Host, sie wegzulassen.", u"Installali, o chiedi all'host di escluderli.", u"Instálalo, o pide al anfitrión que no lo use.", u"Installeer het, of vraag de host om het weg te laten.", u"Installera det, eller be värden utelämna det."}},
    {"To join, import it, or ask the host to leave it out.", {u"Importez-le, ou demandez à l'hôte de s'en passer.", u"Importiere sie oder bitte den Host, sie wegzulassen.", u"Importali, o chiedi all'host di escluderli.", u"Impórtalo, o pide al anfitrión que no lo use.", u"Importeer het, of vraag de host om het weg te laten.", u"Importera det, eller be värden utelämna det."}},
    {"The host's RetroWars files were made by another version of the import.", {u"Les fichiers RetroWars de l'hôte viennent d'une autre version de l'import.", u"Die RetroWars-Dateien des Hosts stammen von einer anderen Importversion.", u"I file RetroWars dell'host vengono da un'altra versione dell'importazione.", u"Los archivos RetroWars del anfitrión son de otra versión de la importación.", u"De RetroWars-bestanden van de host zijn met een andere importversie gemaakt.", u"Värdens RetroWars-filer gjordes med en annan version av importen."}},
    {"Update the game on both PCs and import RetroWars again.", {u"Mettez le jeu à jour sur les deux PC et réimportez RetroWars.", u"Aktualisiert das Spiel auf beiden PCs und importiert RetroWars neu.", u"Aggiornate il gioco su entrambi i PC e reimportate RetroWars.", u"Actualizad el juego en ambos PC e importad RetroWars de nuevo.", u"Werk het spel op beide pc's bij en importeer RetroWars opnieuw.", u"Uppdatera spelet på båda datorerna och importera RetroWars igen."}},
    {"To host with RetroWars, import all of it again with this version.", {u"Pour héberger avec RetroWars, réimportez tout avec cette version.", u"Um mit RetroWars zu hosten, importiere alles neu mit dieser Version.", u"Per ospitare con RetroWars, reimporta tutto con questa versione.", u"Para jugar con RetroWars, impórtalo todo de nuevo con esta versión.", u"Importeer alles van RetroWars opnieuw met deze versie om ermee te hosten.", u"Importera hela RetroWars igen med den här versionen för att använda det."}},
    {"No extra content is installed on this PC.", {u"Aucun contenu en plus n'est installé sur ce PC.", u"Auf diesem PC sind keine Zusatzinhalte installiert.", u"Su questo PC non ci sono contenuti extra.", u"En este PC no hay contenido extra instalado.", u"Er is geen extra inhoud op deze pc geïnstalleerd.", u"Inget extrainnehåll är installerat på den här datorn."}},
    {"Your games have RetroWars's maps, characters and weapons.", {u"Vos parties ont les cartes, personnages et armes de RetroWars.", u"Deine Spiele haben Karten, Figuren und Waffen von RetroWars.", u"Le tue partite hanno mappe, personaggi e armi di RetroWars.", u"Tus partidas tienen mapas, personajes y armas de RetroWars.", u"Je spellen hebben de mappen, personages en wapens van RetroWars.", u"Dina spel har RetroWars banor, figurer och vapen."}},
    {"Your games have the maps, characters and weapons of both.", {u"Vos parties ont les cartes, personnages et armes des deux.", u"Deine Spiele haben Karten, Figuren und Waffen von beiden.", u"Le tue partite hanno mappe, personaggi e armi di entrambi.", u"Tus partidas tienen mapas, personajes y armas de ambos.", u"Je spellen hebben de mappen, personages en wapens van beide.", u"Dina spel har bådas banor, figurer och vapen."}},
    {"Only players who have both installed can join.", {u"Seuls les joueurs qui ont les deux peuvent rejoindre.", u"Nur Spieler, die beides haben, können beitreten.", u"Possono unirsi solo i giocatori che hanno entrambi.", u"Solo pueden unirse los jugadores que tengan ambos.", u"Alleen spelers die beide hebben kunnen meedoen.", u"Bara spelare som har båda kan gå med."}},
    {"Your games have only Nightfire's own content.", {u"Vos parties n'ont que le contenu de Nightfire.", u"Deine Spiele haben nur Nightfires eigene Inhalte.", u"Le tue partite hanno solo i contenuti di Nightfire.", u"Tus partidas solo tienen el contenido de Nightfire.", u"Je spellen hebben alleen de inhoud van Nightfire zelf.", u"Dina spel har bara Nightfires eget innehåll."}},
    {"Not installed", {u"Non installé", u"Nicht installiert", u"Non installato", u"No instalado", u"Niet geïnstalleerd", u"Inte installerat"}},
    {"Your games have the PC version's maps, characters and guns.", {u"Vos parties ont les cartes, personnages et armes de la version PC.", u"Deine Spiele haben Karten, Figuren und Waffen der PC-Version.", u"Le tue partite hanno mappe, personaggi e armi della versione PC.", u"Tus partidas tienen mapas, personajes y armas de la versión de PC.", u"Je spellen hebben de mappen, personages en wapens van de pc-versie.", u"Dina spel har PC-versionens banor, figurer och vapen."}},
    {"Only players who have them too can join.", {u"Seuls les joueurs qui les ont aussi peuvent rejoindre.", u"Nur Spieler, die sie auch haben, können beitreten.", u"Possono unirsi solo i giocatori che li hanno.", u"Solo pueden unirse los jugadores que también los tengan.", u"Alleen spelers die ze ook hebben kunnen meedoen.", u"Bara spelare som också har dem kan gå med."}},
    {"Everyone can join.", {u"Tout le monde peut rejoindre.", u"Jeder kann beitreten.", u"Tutti possono unirsi.", u"Todos pueden unirse.", u"Iedereen kan meedoen.", u"Alla kan gå med."}},
    {"This game uses content from the PC version that is not installed here.", {u"Cette partie utilise du contenu de la version PC qui n'est pas installé ici.", u"Dieses Spiel nutzt Inhalte der PC-Version, die hier nicht installiert sind.", u"Questa partita usa contenuti della versione PC non installati qui.", u"Esta partida usa contenido de la versión de PC que no está instalado aquí.", u"Dit spel gebruikt inhoud van de pc-versie die hier niet is geïnstalleerd.", u"Spelet använder innehåll från PC-versionen som inte är installerat här."}},
    {"Opening an online game...", {u"Ouverture d'une partie en ligne...", u"Online-Spiel wird eröffnet...", u"Apertura di una partita online...", u"Abriendo una partida en línea...", u"Online spel wordt geopend...", u"Öppnar ett onlinespel..."}},
    {"Joining...", {u"Connexion...", u"Beitritt läuft...", u"Accesso in corso...", u"Uniéndose...", u"Bezig met meedoen...", u"Ansluter..."}},
    {"Type the host's code", {u"Tapez le code de l'hôte", u"Gib den Code des Hosts ein", u"Digita il codice dell'host", u"Escribe el código del anfitrión", u"Typ de code van de host", u"Skriv värdens kod"}},
    {"That is not a code", {u"Ce n'est pas un code", u"Das ist kein Code", u"Non è un codice", u"Eso no es un código", u"Dat is geen code", u"Det är ingen kod"}},
    {"There is no game with that code.", {u"Aucune partie n'a ce code.", u"Es gibt kein Spiel mit diesem Code.", u"Nessuna partita ha questo codice.", u"No hay ninguna partida con ese código.", u"Er is geen spel met die code.", u"Det finns inget spel med den koden."}},
    {"That game is full.", {u"Cette partie est complète.", u"Dieses Spiel ist voll.", u"Quella partita è al completo.", u"Esa partida está llena.", u"Dat spel is vol.", u"Det spelet är fullt."}},
    {"The host has another version of the game.", {u"L'hôte a une autre version du jeu.", u"Der Host hat eine andere Version des Spiels.", u"L'host ha un'altra versione del gioco.", u"El anfitrión tiene otra versión del juego.", u"De host heeft een andere versie van het spel.", u"Värden har en annan version av spelet."}},
    {"The online server could not be reached.", {u"Le serveur en ligne est injoignable.", u"Der Online-Server ist nicht erreichbar.", u"Impossibile raggiungere il server online.", u"No se pudo contactar con el servidor en línea.", u"De onlineserver is niet bereikbaar.", u"Onlineservern kunde inte nås."}},
    {"The host did not answer.", {u"L'hôte n'a pas répondu.", u"Der Host hat nicht geantwortet.", u"L'host non ha risposto.", u"El anfitrión no respondió.", u"De host antwoordde niet.", u"Värden svarade inte."}},
    {"Code:", {u"Code :", u"Code:", u"Codice:", u"Código:", u"Code:", u"Kod:"}},
    {"Arena and Team Arena are the modes made for this.", {u"Arène et Arène en équipe sont les modes prévus pour cela.", u"Arena und Team-Arena sind die Modi dafür.", u"Arena e Arena a squadre sono le modalità adatte.", u"Arena y Arena por equipos son los modos indicados.", u"Arena en Teamarena zijn de modi hiervoor.", u"Arena och Lagarena är lägena för detta."}},
    {"The network could not be opened.", {u"Le réseau n'a pas pu être ouvert.", u"Das Netzwerk konnte nicht geöffnet werden.", u"Impossibile aprire la rete.", u"No se pudo abrir la red.", u"Het netwerk kon niet worden geopend.", u"Nätverket kunde inte öppnas."}},
    {"Waiting for the host...", {u"En attente de l'hôte...", u"Warten auf den Host...", u"In attesa dell'host...", u"Esperando al anfitrión...", u"Wachten op de host...", u"Väntar på värden..."}},
    {"Waiting for another player to join.", {u"En attente d'un autre joueur.", u"Warten auf einen weiteren Spieler.", u"In attesa di un altro giocatore.", u"Esperando a otro jugador.", u"Wachten op een andere speler.", u"Väntar på en spelare till."}},
    {"A match needs two players. Add a bot on the AI Bots page.", {u"Une partie demande deux joueurs. Ajoutez un bot dans la page Bots IA.", u"Ein Spiel braucht zwei Spieler. Füge auf der Seite KI-Bots einen Bot hinzu.", u"Una partita richiede due giocatori. Aggiungi un bot nella pagina Bot IA.", u"Una partida necesita dos jugadores. Añade un bot en la página de bots de IA.", u"Een potje heeft twee spelers nodig. Voeg een bot toe op de pagina AI-bots.", u"En match kräver två spelare. Lägg till en bot på sidan AI-bottar."}},
    {"Both teams need a player.", {u"Chaque équipe a besoin d'un joueur.", u"Beide Teams brauchen einen Spieler.", u"Ogni squadra ha bisogno di un giocatore.", u"Cada equipo necesita un jugador.", u"Beide teams hebben een speler nodig.", u"Båda lagen behöver en spelare."}},
    {"You are missing the PC maps. Add the PC version's files to play them.", {u"Il vous manque les cartes PC. Ajoutez les fichiers de la version PC.", u"Dir fehlen die PC-Karten. Füge die Dateien der PC-Version hinzu.", u"Ti mancano le mappe PC. Aggiungi i file della versione PC.", u"Te faltan los mapas de PC. Añade los archivos de la versión de PC.", u"Je mist de pc-mappen. Voeg de bestanden van de pc-versie toe.", u"Du saknar PC-banorna. Lägg till PC-versionens filer."}},
    // the cheat list
    {"Category", {u"Catégorie", u"Kategorie", u"Categoria", u"Categoría", u"Categorie", u"Kategori"}},
    {"MISSIONS", {u"Missions", u"Missionen", u"Missioni", u"Misiones", u"Missies", u"Uppdrag"}},
    {"UPGRADES", {u"Améliorations", u"Aufrüstungen", u"Aggiornamenti", u"Mejoras", u"Upgrades", u"Uppgraderingar"}},
    {"MP SKINS", {u"Persos MJ", u"MP-Skins", u"Skin MG", u"Skins MJ", u"MP-uiterlijken", u"MP-utseenden"}},
    {"MP SCENARIOS", {u"Scénarios MJ", u"MP-Szenarien", u"Scenari MG", u"Escenarios MJ", u"MP-scenario's", u"MP-scenarier"}},
    {"Unlocking secrets here breaks the game's progression: you no longer earn them by playing. Unlock anyway?", {u"Débloquer des secrets ici casse la progression du jeu : vous ne les gagnerez plus en jouant. Débloquer quand même ?", u"Geheimnisse hier freizuschalten stört den Spielfortschritt: Du erspielst sie dir nicht mehr. Trotzdem freischalten?", u"Sbloccare i segreti qui rompe la progressione del gioco: non li otterrai più giocando. Sbloccare comunque?", u"Desbloquear secretos aquí rompe la progresión del juego: ya no los ganarás jugando. ¿Desbloquear igualmente?", u"Geheimen hier ontgrendelen verstoort de voortgang van het spel: je verdient ze niet meer door te spelen. Toch ontgrendelen?", u"Att låsa upp hemligheter här bryter spelets progression: du vinner dem inte längre genom att spela. Lås upp ändå?"}},
    {"Grid view", {u"Vue en grille", u"Rasteransicht", u"Vista a griglia", u"Vista de cuadrícula", u"Rasterweergave", u"Rutnätsvy"}},
    {"Dossier", {u"Dossier", u"Dossier", u"Dossier", u"Expediente", u"Dossier", u"Dossier"}},
    {"PLAYER OPTIONS", {u"Options du joueur", u"Spieleroptionen", u"Opzioni giocatore", u"Opciones de jugador", u"Spelersopties", u"Spelaralternativ"}},
    {"Move to MI6", {u"Passer au MI6", u"Zum MI6", u"Sposta nell'MI6", u"Pasar al MI6", u"Naar MI6", u"Flytta till MI6"}},
    {"Move to Phoenix", {u"Passer au Phoenix", u"Zu Phoenix", u"Sposta in Phoenix", u"Pasar a Phoenix", u"Naar Phoenix", u"Flytta till Phoenix"}},
    {"Remove bot", {u"Retirer le bot", u"Bot entfernen", u"Rimuovi bot", u"Quitar bot", u"Bot verwijderen", u"Ta bort bot"}},
    {"Character", {u"Personnage", u"Figur", u"Personaggio", u"Personaje", u"Personage", u"Figur"}},
    {"Health handicap", {u"Handicap de santé", u"Gesundheitshandicap", u"Handicap salute", u"Hándicap de salud", u"Gezondheidshandicap", u"Hälsohandikapp"}},
    {"Player", {u"Joueur", u"Spieler", u"Giocatore", u"Jugador", u"Speler", u"Spelare"}},
    {"ROW OPTIONS", {u"OPTIONS DE LA LIGNE", u"ZEILENOPTIONEN", u"OPZIONI DELLA RIGA", u"OPCIONES DE LA FILA", u"RIJOPTIES", u"RADALTERNATIV"}},
    {"PLAYERS 2-4: A ON YOUR OWN ROW", {u"JOUEURS 2-4 : A SUR VOTRE LIGNE", u"SPIELER 2-4: A AUF DER EIGENEN ZEILE", u"GIOCATORI 2-4: A SULLA PROPRIA RIGA", u"JUGADORES 2-4: A EN TU FILA", u"SPELERS 2-4: A OP JE EIGEN RIJ", u"SPELARE 2-4: A PÅ DIN EGEN RAD"}},
    {"Mute", {u"Couper le son", u"Stummschalten", u"Silenzia", u"Silenciar", u"Dempen", u"Tysta"}},
    {"Unmute", {u"Rétablir le son", u"Stummschaltung aufheben", u"Riattiva", u"Activar sonido", u"Dempen opheffen", u"Slå på ljud"}},
    {"MUTED", {u"MUET", u"STUMM", u"SILENZIATO", u"SILENCIADO", u"GEDEMPT", u"TYST"}},
    {"Kick", {u"Exclure", u"Rauswerfen", u"Espelli", u"Expulsar", u"Verwijderen", u"Sparka ut"}},
    {"The host removed you from the game.", {u"L'hôte vous a exclu de la partie.", u"Der Host hat dich aus dem Spiel entfernt.", u"L'host ti ha rimosso dalla partita.", u"El anfitrión te ha expulsado de la partida.", u"De host heeft je uit het spel verwijderd.", u"Värden tog bort dig från spelet."}},
    {"List view", {u"Vue en liste", u"Listenansicht", u"Vista a elenco", u"Vista de lista", u"Lijstweergave", u"Listvy"}},
    {"Use cheat", {u"Utiliser le code", u"Cheat benutzen", u"Usa trucco", u"Usar truco", u"Cheat gebruiken", u"Använd fusk"}},
    {"Keypad", {u"Clavier du jeu", u"Tastenfeld", u"Tastierino", u"Teclado del juego", u"Toetsenblok", u"Knappsats"}},
    {"Choose how to play this mission", {u"Choisissez comment jouer cette mission", u"Wähle, wie du diese Mission spielst", u"Scegli come giocare questa missione", u"Elige cómo jugar esta misión", u"Kies hoe je deze missie speelt", u"Välj hur du spelar det här uppdraget"}},
    {"Start mission", {u"Commencer la mission", u"Mission starten", u"Inizia missione", u"Empezar misión", u"Missie starten", u"Starta uppdraget"}},
    {"Modifiers", {u"Modificateurs", u"Modifikatoren", u"Modificatori", u"Modificadores", u"Aanpassingen", u"Modifierare"}},
    {"SUV", {u"4x4", u"Geländewagen", u"Fuoristrada", u"Todoterreno", u"Terreinwagen", u"Stadsjeep"}},
    {"Armour", {u"Blindage", u"Panzerung", u"Corazza", u"Blindaje", u"Pantser", u"Rustning"}},
    {"Normal", {u"Normal", u"Normal", u"Normale", u"Normal", u"Normaal", u"Normal"}},
    {"Double", {u"Double", u"Doppelt", u"Doppia", u"Doble", u"Dubbel", u"Dubbel"}},
    {"Triple", {u"Triple", u"Dreifach", u"Tripla", u"Triple", u"Driedubbel", u"Tredubbel"}},
    {"Quadruple", {u"Quadruple", u"Vierfach", u"Quadrupla", u"Cuádruple", u"Vierdubbel", u"Fyrdubbel"}},
    {"Armour, super bullets, speed and berserk for this mission.", {u"Blindage, super balles, vitesse et berserk pour cette mission.", u"Panzerung, Superkugeln, Tempo und Berserker für diese Mission.", u"Corazza, super proiettili, velocità e furia per questa missione.", u"Blindaje, superbalas, velocidad y furia para esta misión.", u"Pantser, superkogels, snelheid en berserk voor deze missie.", u"Rustning, superkulor, fart och bärsärk för det här uppdraget."}},
    {"The armour your vehicle comes with.", {u"Le blindage d'origine de votre véhicule.", u"Die normale Panzerung deines Fahrzeugs.", u"La corazza di serie del tuo veicolo.", u"El blindaje de serie de tu vehículo.", u"Het gewone pantser van je voertuig.", u"Fordonets vanliga rustning."}},
    {"The mission as it is, with the modifiers you switch on.", {u"La mission d'origine, avec les modificateurs activés.", u"Die Mission, wie sie ist, mit den gewählten Modifikatoren.", u"La missione originale, con i modificatori attivati.", u"La misión original, con los modificadores activados.", u"De missie zoals ze is, met de gekozen aanpassingen.", u"Uppdraget som det är, med de modifierare du slår på."}},
    {"Assisted", {u"Assistée", u"Geführt", u"Assistita", u"Asistida", u"Met hulp", u"Med hjälp"}},
    {"Manual", {u"Manuelle", u"Manuell", u"Manuale", u"Manual", u"Handmatig", u"Manuell"}},
    {"The guided version: automatic driving, scoping and slow motion.", {u"Version guidée : conduite, visée et ralentis automatiques.", u"Geführte Version: Fahren, Zielen und Zeitlupe automatisch.", u"Versione guidata: guida, mirino e rallentatore automatici.", u"Versión guiada: conducción, mira y cámara lenta automáticas.", u"Begeleide versie: rijden, richten en slow motion automatisch.", u"Guidad version: automatisk körning, sikte och slow motion."}},
    {"The full version: you drive and aim yourself.", {u"Version complète : vous conduisez et visez vous-même.", u"Volle Version: du fährst und zielst selbst.", u"Versione completa: guidi e miri tu.", u"Versión completa: conduces y apuntas tú.", u"Volledige versie: je rijdt en richt zelf.", u"Full version: du kör och siktar själv."}},
    {"List of cheats", {u"Liste des codes", u"Cheat-Liste", u"Elenco dei trucchi", u"Lista de trucos", u"Lijst met cheats", u"Lista över fusk"}},
    {"Every code in the game, and what it does", {u"Tous les codes du jeu et leurs effets", u"Alle Codes des Spiels und was sie bewirken", u"Tutti i codici del gioco e i loro effetti", u"Todos los códigos del juego y lo que hacen", u"Alle codes van het spel en wat ze doen", u"Alla koder i spelet och vad de gör"}},
    {"All missions", {u"Toutes les missions", u"Alle Missionen", u"Tutte le missioni", u"Todas las misiones", u"Alle missies", u"Alla uppdrag"}},
    {"Play on to open each mission.", {u"Progressez pour ouvrir chaque mission.", u"Spiel weiter, um jede Mission zu öffnen.", u"Continua a giocare per aprire ogni missione.", u"Sigue jugando para abrir cada misión.", u"Speel door om elke missie te openen.", u"Spela vidare för att öppna varje uppdrag."}},
    {"All MP skins", {u"Tous les persos MJ", u"Alle MP-Skins", u"Tutte le skin MG", u"Todos los skins MJ", u"Alle MP-uiterlijken", u"Alla MP-utseenden"}},
    {"Earn silver and platinum medals.", {u"Gagnez des médailles d'argent et de platine.", u"Hol dir Silber- und Platinmedaillen.", u"Vinci medaglie d'argento e di platino.", u"Gana medallas de plata y platino.", u"Verdien zilveren en platina medailles.", u"Vinn silver- och platinamedaljer."}},
    {"All MP scenarios", {u"Tous les scénarios MJ", u"Alle MP-Szenarien", u"Tutti gli scenari MG", u"Todos los escenarios MJ", u"Alle MP-scenario's", u"Alla MP-scenarier"}},
    {"Earn silver medals.", {u"Gagnez des médailles d'argent.", u"Hol dir Silbermedaillen.", u"Vinci medaglie d'argento.", u"Gana medallas de plata.", u"Verdien zilveren medailles.", u"Vinn silvermedaljer."}},
    {"All upgrades", {u"Toutes les améliorations", u"Alle Aufrüstungen", u"Tutti gli aggiornamenti", u"Todas las mejoras", u"Alle upgrades", u"Alla uppgraderingar"}},
    {"Earn gold medals.", {u"Gagnez des médailles d'or.", u"Hol dir Goldmedaillen.", u"Vinci medaglie d'oro.", u"Gana medallas de oro.", u"Verdien gouden medailles.", u"Vinn guldmedaljer."}},
    {"Super bullets", {u"Super balles", u"Superkugeln", u"Super proiettili", u"Superbalas", u"Superkogels", u"Superkulor"}},
    {"Your shots explode and do double damage.", {u"Vos tirs explosent et font deux fois plus de dégâts.", u"Deine Schüsse explodieren und richten doppelten Schaden an.", u"I tuoi colpi esplodono e fanno il doppio dei danni.", u"Tus disparos explotan y hacen el doble de daño.", u"Je schoten ontploffen en doen dubbele schade.", u"Dina skott exploderar och gör dubbel skada."}},
    {"Berserk", {u"Berserk", u"Berserker", u"Furia", u"Furia", u"Berserk", u"Bärsärk"}},
    {"Full health, unlimited ammo, super bullets and double speed.", {u"Santé pleine, munitions illimitées, super balles et double vitesse.", u"Volle Gesundheit, unbegrenzte Munition, Superkugeln und doppeltes Tempo.", u"Salute piena, munizioni illimitate, super proiettili e doppia velocità.", u"Salud completa, munición ilimitada, superbalas y doble velocidad.", u"Volle gezondheid, onbeperkte munitie, superkogels en dubbele snelheid.", u"Full hälsa, obegränsad ammunition, superkulor och dubbel fart."}},
    {"Double speed", {u"Double vitesse", u"Doppeltes Tempo", u"Doppia velocità", u"Doble velocidad", u"Dubbele snelheid", u"Dubbel fart"}},
    {"The whole mission runs twice as fast.", {u"Toute la mission va deux fois plus vite.", u"Die ganze Mission läuft doppelt so schnell.", u"L'intera missione va al doppio della velocità.", u"Toda la misión va el doble de rápido.", u"De hele missie gaat twee keer zo snel.", u"Hela uppdraget går dubbelt så fort."}},
    {"Speed trails", {u"Traînées de vitesse", u"Temposchlieren", u"Scie di velocità", u"Estelas de velocidad", u"Snelheidsstrepen", u"Fartstrimmor"}},
    {"The speed blur is always on.", {u"Le flou de vitesse est toujours actif.", u"Die Tempounschärfe ist immer an.", u"La sfocatura da velocità è sempre attiva.", u"El desenfoque de velocidad está siempre activo.", u"De snelheidsvervaging staat altijd aan.", u"Fartoskärpan är alltid på."}},
    {"Twice the armour on your vehicle.", {u"Deux fois plus de blindage sur votre véhicule.", u"Doppelt so viel Panzerung an deinem Fahrzeug.", u"Il doppio della corazza sul tuo veicolo.", u"El doble de blindaje en tu vehículo.", u"Twee keer zoveel pantser op je voertuig.", u"Dubbelt så mycket rustning på ditt fordon."}},
    {"Three times the armour on your vehicle.", {u"Trois fois plus de blindage sur votre véhicule.", u"Dreimal so viel Panzerung an deinem Fahrzeug.", u"Il triplo della corazza sul tuo veicolo.", u"El triple de blindaje en tu vehículo.", u"Drie keer zoveel pantser op je voertuig.", u"Tre gånger så mycket rustning på ditt fordon."}},
    {"Four times the armour on your vehicle.", {u"Quatre fois plus de blindage sur votre véhicule.", u"Viermal so viel Panzerung an deinem Fahrzeug.", u"Il quadruplo della corazza sul tuo veicolo.", u"El cuádruple de blindaje en tu vehículo.", u"Vier keer zoveel pantser op je voertuig.", u"Fyra gånger så mycket rustning på ditt fordon."}},
    {"Enemies Vanquished in an SUV. It does not score.", {u"Enemies Vanquished en 4x4, sans score.", u"Enemies Vanquished im Geländewagen, ohne Wertung.", u"Enemies Vanquished con un fuoristrada, senza punteggio.", u"Enemies Vanquished en un todoterreno, sin puntuación.", u"Enemies Vanquished in een terreinwagen, zonder score.", u"Enemies Vanquished i en stadsjeep, utan poäng."}},
    {"Missiles", {u"Missiles", u"Raketen", u"Missili", u"Misiles", u"Raketten", u"Missiler"}},
    {"Two", {u"Deux", u"Zwei", u"Due", u"Dos", u"Twee", u"Två"}},
    {"Four", {u"Quatre", u"Vier", u"Quattro", u"Cuatro", u"Vier", u"Fyra"}},
    {"Your missiles fire two at a time, as before Q's upgrade.", {u"Vos missiles partent par deux, comme avant l'amélioration de Q.", u"Deine Raketen starten zu zweit, wie vor Qs Aufrüstung.", u"I tuoi missili partono a due a due, come prima del potenziamento di Q.", u"Tus misiles salen de dos en dos, como antes de la mejora de Q.", u"Je raketten gaan per twee, zoals voor Q's upgrade.", u"Dina missiler avfyras två åt gången, som före Q:s uppgradering."}},
    {"Q's upgrade: your missiles fire four at a time.", {u"L'amélioration de Q : vos missiles partent par quatre.", u"Qs Aufrüstung: deine Raketen starten zu viert.", u"Il potenziamento di Q: i tuoi missili partono a quattro a quattro.", u"La mejora de Q: tus misiles salen de cuatro en cuatro.", u"Q's upgrade: je raketten gaan per vier.", u"Q:s uppgradering: dina missiler avfyras fyra åt gången."}},
    {"Bonus race", {u"Course bonus", u"Bonusrennen", u"Gara bonus", u"Carrera extra", u"Bonusrace", u"Bonuslopp"}},
    {"A race in place of Enemies Vanquished. It does not score.", {u"Une course à la place d'Enemies Vanquished, sans score.", u"Ein Rennen anstelle von Enemies Vanquished, ohne Wertung.", u"Una gara al posto di Enemies Vanquished, senza punteggio.", u"Una carrera en lugar de Enemies Vanquished, sin puntuación.", u"Een race in plaats van Enemies Vanquished, zonder score.", u"Ett lopp i stället för Enemies Vanquished, utan poäng."}},
    {"Press ~A to continue", {u"Appuyez sur ~A pour continuer", u"Drücke ~A, um fortzufahren", u"Premi ~A per continuare", u"Pulsa ~A para continuar", u"Druk op ~A om door te gaan", u"Tryck på ~A för att fortsätta"}},
    {"Cancel", {u"Annuler", u"Abbrechen", u"Annulla", u"Cancelar", u"Annuleren", u"Avbryt"}},

    // QUIT on the main menu
    {"Quit", {u"Quitter", u"Beenden", u"Esci", u"Salir", u"Afsluiten", u"Avsluta"}},
    {"Exit the game.", {u"Quitter le jeu.", u"Spiel beenden.", u"Esci dal gioco.", u"Salir del juego.", u"Het spel afsluiten.", u"Avsluta spelet."}},
    {"Are you sure you want to exit?", {u"Voulez-vous vraiment quitter ?", u"Möchtest du das Spiel wirklich beenden?", u"Vuoi davvero uscire?", u"¿Seguro que quieres salir?", u"Weet je zeker dat je wilt afsluiten?", u"Är du säker på att du vill avsluta?"}},
    // the AI Bots page
    {"Number of bots", {u"Nombre de bots", u"Anzahl der Bots", u"Numero di bot", u"Número de bots", u"Aantal bots", u"Antal bottar"}},
    {"bots", {u"bots", u"Bots", u"bot", u"bots", u"bots", u"bottar"}},
    {"Difficulty for all", {u"Difficulté pour tous", u"Schwierigkeit für alle", u"Difficoltà per tutti", u"Dificultad para todos", u"Moeilijkheid voor allen", u"Svårighet för alla"}},
    {"Difficulty", {u"Difficulté", u"Schwierigkeit", u"Difficoltà", u"Dificultad", u"Moeilijkheid", u"Svårighet"}},
    {"Personality", {u"Personnalité", u"Charakter", u"Personalità", u"Personalidad", u"Karakter", u"Personlighet"}},
    {"Level", {u"Niveau", u"Stufe", u"Livello", u"Nivel", u"Niveau", u"Nivå"}},
    {"Easy", {u"Facile", u"Leicht", u"Facile", u"Fácil", u"Makkelijk", u"Lätt"}},
    {"Default", {u"Par défaut", u"Standard", u"Predefinita", u"Predeterminada", u"Standaard", u"Standard"}},
    {"Hard", {u"Difficile", u"Schwer", u"Difficile", u"Difícil", u"Moeilijk", u"Svår"}},
    {"Mixed", {u"Variée", u"Gemischt", u"Mista", u"Variada", u"Gemengd", u"Blandad"}},
    {"Teams", {u"Équipes", u"Teams", u"Squadre", u"Equipos", u"Teams", u"Lag"}},
    {"Even", {u"Équilibrées", u"Ausgeglichen", u"Equilibrate", u"Equilibrados", u"Gelijk", u"Jämna"}},
    {"All MI6", {u"Tous au MI6", u"Alle MI6", u"Tutti MI6", u"Todos MI6", u"Allen MI6", u"Alla MI6"}},
    {"All Phoenix", {u"Tous chez Phoenix", u"Alle Phoenix", u"Tutti Phoenix", u"Todos Phoenix", u"Allen Phoenix", u"Alla Phoenix"}},
    {"Shuffle characters", {u"Mélanger les personnages", u"Figuren mischen", u"Mescola i personaggi", u"Mezclar personajes", u"Personages schudden", u"Blanda figurer"}},
    {"Skills", {u"Compétences", u"Fähigkeiten", u"Abilità", u"Habilidades", u"Vaardigheden", u"Färdigheter"}},
    {"Give these skills to all bots", {u"Donner ces compétences à tous", u"Diese Fähigkeiten allen geben", u"Dai queste abilità a tutti", u"Dar estas habilidades a todos", u"Geef alle bots deze vaardigheden", u"Ge alla bottar färdigheterna"}},
    {"Edit", {u"Éditer", u"Bearbeiten", u"Modifica", u"Editar", u"Bewerken", u"Redigera"}},
    {"Aggression", {u"Agressivité", u"Aggression", u"Aggressività", u"Agresividad", u"Agressie", u"Aggression"}},
    {"Speed", {u"Vitesse", u"Tempo", u"Velocità", u"Velocidad", u"Snelheid", u"Fart"}},
    {"Reactions", {u"Réflexes", u"Reaktion", u"Riflessi", u"Reflejos", u"Reactie", u"Reaktion"}},
    {"Recovery", {u"Récup.", u"Erholung", u"Recupero", u"Recuperar", u"Herstel", u"Läkning"}},
    {"Health", {u"Santé", u"Gesundheit", u"Salute", u"Salud", u"Gezondheid", u"Hälsa"}},
    {"Extremely Fast", {u"Extrêmement rapide", u"Extrem schnell", u"Rapidissima", u"Rapidísima", u"Extreem snel", u"Extremt snabb"}},
    {"Fastest", {u"La plus rapide", u"Am schnellsten", u"La più rapida", u"La más rápida", u"Snelst", u"Snabbast"}},
    {"Extremely Slow", {u"Extrêmement lente", u"Extrem langsam", u"Lentissima", u"Lentísima", u"Extreem traag", u"Extremt långsam"}},
    {"Slowest", {u"La plus lente", u"Am langsamsten", u"La più lenta", u"La más lenta", u"Traagst", u"Långsammast"}},
    {"Bots aim worse, react and recover more slowly, and have less health.", {u"Les bots visent moins bien, réagissent plus lentement et ont moins de santé.", u"Bots zielen schlechter, reagieren langsamer und haben weniger Gesundheit.", u"I bot mirano peggio, reagiscono più lentamente e hanno meno salute.", u"Los bots apuntan peor, reaccionan más despacio y tienen menos salud.", u"Bots richten slechter, reageren trager en hebben minder gezondheid.", u"Bottarna siktar sämre, reagerar långsammare och har mindre hälsa."}},
    {"Every bot keeps the skills its character came with.", {u"Chaque bot garde les compétences de son personnage.", u"Jeder Bot behält die Fähigkeiten seiner Figur.", u"Ogni bot mantiene le abilità del suo personaggio.", u"Cada bot conserva las habilidades de su personaje.", u"Elke bot houdt de vaardigheden van zijn personage.", u"Varje bot behåller sin figurs egna färdigheter."}},
    {"Bots aim better, react and recover faster, and are bolder.", {u"Les bots visent mieux, réagissent plus vite et sont plus audacieux.", u"Bots zielen besser, reagieren schneller und sind mutiger.", u"I bot mirano meglio, reagiscono più in fretta e sono più audaci.", u"Los bots apuntan mejor, reaccionan antes y son más audaces.", u"Bots richten beter, reageren sneller en durven meer.", u"Bottarna siktar bättre, reagerar snabbare och är djärvare."}},
    {"The bots differ in how good they are.", {u"Les bots n'ont pas tous le même niveau.", u"Die Bots sind unterschiedlich gut.", u"I bot non sono tutti dello stesso livello.", u"No todos los bots tienen el mismo nivel.", u"De bots zijn niet allemaal even goed.", u"Bottarna är olika bra."}},
    {"In this mode everyone fights everyone.", {u"Dans ce mode, c'est chacun pour soi.", u"In diesem Modus kämpft jeder gegen jeden.", u"In questa modalità è tutti contro tutti.", u"En este modo es todos contra todos.", u"In deze modus vecht iedereen tegen iedereen.", u"I det här läget slåss alla mot alla."}},
    {"Players count too. Edit a bot to change only its team.", {u"Les joueurs comptent aussi. Éditez un bot pour changer sa seule équipe.", u"Spieler zählen mit. Bearbeite einen Bot, um nur sein Team zu ändern.", u"Contano anche i giocatori. Modifica un bot per cambiare solo la sua squadra.", u"Los jugadores también cuentan. Edita un bot para cambiar solo su equipo.", u"Spelers tellen mee. Bewerk een bot om alleen zijn team te wijzigen.", u"Spelare räknas också. Redigera en bot för att bara byta dess lag."}},
    {"Gives every bot another character, with its own personality.", {u"Donne à chaque bot un autre personnage, avec sa personnalité.", u"Gibt jedem Bot eine andere Figur mit eigener Persönlichkeit.", u"Dà a ogni bot un altro personaggio, con la sua personalità.", u"Da a cada bot otro personaje, con su personalidad.", u"Geeft elke bot een ander personage, met eigen persoonlijkheid.", u"Ger varje bot en annan figur med egen personlighet."}},
    {"Starts from the character's own skills. The personality stays.", {u"Part des compétences du personnage. La personnalité reste.", u"Geht von den Fähigkeiten der Figur aus. Die Persönlichkeit bleibt.", u"Parte dalle abilità del personaggio. La personalità resta.", u"Parte de las habilidades del personaje. La personalidad se mantiene.", u"Gaat uit van de vaardigheden van het personage. De persoonlijkheid blijft.", u"Utgår från figurens färdigheter. Personligheten behålls."}},
    {"Not the personality, and not to characters whose skills are fixed.", {u"Pas la personnalité, ni aux personnages aux compétences fixes.", u"Nicht die Persönlichkeit und nicht an Figuren mit festen Fähigkeiten.", u"Non la personalità, né ai personaggi con abilità fisse.", u"No la personalidad, ni a personajes con habilidades fijas.", u"Niet de persoonlijkheid, en niet aan personages met vaste vaardigheden.", u"Inte personligheten, och inte till figurer med fasta färdigheter."}},
};

// the column of kEntries for the language the game runs in, -1 for English
int Column() {
    switch (game::GameLanguage()) {
        case game::kFrench: return 0;
        case game::kGerman: return 1;
        case game::kItalian: return 2;
        case game::kSpanish: return 3;
        case game::kDutch: return 4;
        case game::kSwedish: return 5;
        default: return -1;
    }
}

bool Same(std::string_view a, std::string_view b) {
    auto upper = [](char c) { return std::toupper(uint8_t(c)); };
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) {
               return upper(x) == upper(y);
           });
}

const char16_t* Translation(std::string_view english) {
    for (const Entry& e : kEntries)
        if (Same(e.english, english)) return e.text[Column()].data();
    return nullptr;
}

bool WordChar(char c) { return std::isalnum(uint8_t(c)) != 0; }

// the longest phrase with a translation at each word start
std::u16string Translate(std::string_view text) {
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        const char16_t* found = nullptr;
        size_t end = text.size();
        if (!i || !WordChar(text[i - 1]))
            for (; end > i; end--) {
                bool word_end = end == text.size() || !WordChar(text[end]);
                if (word_end && (found = Translation(text.substr(i, end - i)))) break;
            }
        if (!found) {
            out += char16_t(uint8_t(text[i++]));
            continue;
        }
        out += found;
        i = end;
    }
    return out;
}

// Latin-1 letters keep their place 0x20 below their lower case, as ASCII's; ß has no capital
char16_t Upper(char16_t c) {
    bool ascii = c >= u'a' && c <= u'z';
    bool latin = c >= 0xE0 && c <= 0xFE && c != 0xF7;
    return ascii || latin ? char16_t(c - 0x20) : c;
}

std::u16string Localized(std::string_view english) {
    std::u16string text = Translate(english);
    if (std::none_of(english.begin(), english.end(), [](char c) { return std::islower(uint8_t(c)); }))
        std::transform(text.begin(), text.end(), text.begin(), Upper);
    return text;
}

std::string Latin1(std::string_view english) {
    std::string out;
    for (char16_t c : Localized(english)) out += c <= 0xFF ? char(c) : '?';
    return out;
}

std::string Utf8(std::string_view english) {
    std::string out;
    for (char16_t c : Localized(english)) {
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | c >> 6);
            out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xE0 | c >> 12);
            out += char(0x80 | (c >> 6 & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// the panel asks for every row each frame
using Cache = std::unordered_map<std::string, std::string>;
std::string Cached(Cache& cache, std::string_view english, std::string (*make)(std::string_view)) {
    static std::mutex lock;
    std::lock_guard hold(lock);
    auto [it, added] = cache.try_emplace(std::string(english));
    if (added) it->second = make(english);
    return it->second;
}

}  // namespace

std::string game::GameText(std::string_view english) {
    if (Column() < 0) return std::string(english);
    static Cache caches[kLanguageCount];
    return Cached(caches[Column()], english, Latin1);
}

std::string game::PanelText(std::string_view english) {
    if (Column() < 0) return std::string(english);
    static Cache caches[kLanguageCount];
    return Cached(caches[Column()], english, Utf8);
}
