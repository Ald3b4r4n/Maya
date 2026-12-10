// Maya - the menu's languages. The English text is in the code; this is its
// Brazilian Portuguese translation, looked up by the English text.
#include "frontend/i18n.h"
#include <SDL3/SDL.h>
#include <cstring>
#include <string_view>
#include <unordered_map>

namespace maya {

namespace {

struct Pair { const char* en; const char* pt; };

const Pair kPt[] = {
    // updates
    {"Downloading  %d%%", "Baixando  %d%%"},
    {"Downloading...", "Baixando..."},
    {"Waiting for the installer: confirm the update on the Android screen.", "Aguardando o instalador: confirme a atualização na tela do Android."},
    {"Try again", "Tentar de novo"},
    {"Download and install", "Baixar e instalar"},
    {"Later", "Depois"},
    {"UPDATE AVAILABLE", "ATUALIZAÇÃO DISPONÍVEL"},
    {"you have %s", "você tem a %s"},
    {"UPDATES", "ATUALIZAÇÕES"},
    {"Maya %s. Looks for a new version on GitHub at start.", "Maya %s. Procura uma versão nova no GitHub ao abrir."},
    {"Checking for updates...", "Procurando atualizações..."},
    {"Maya %s is the latest version.", "O Maya %s é a versão mais recente."},
    {"Version %s is available", "A versão %s está disponível"},
    {"Checking...", "Procurando..."},
    {"Check for updates", "Procurar atualizações"},
    {"%d cheat on", "%d trapaça ligada"},
    {"%d cheats on", "%d trapaças ligadas"},
    {" is available: Home > Download and install", " disponível: Início > Baixar e instalar"},
    // home
    {"%d h %02d min", "%d h %02d min"},
    {"%d min", "%d min"},
    {"%d s", "%d s"},
    {"Legacy of the Creator  \xC2\xB7  Windows version 1.04  \xC2\xB7  your own copy", "Legacy of the Creator  \xC2\xB7  versão Windows 1.04  \xC2\xB7  a sua cópia"},
    {"Touch controls", "Controles de toque"},
    {"Mouse and keyboard", "Mouse e teclado"},
    {"GAME FOLDER", "PASTA DO JOGO"},
    {"Septerra Core 1.04 found", "Septerra Core 1.04 encontrado"},
    {"No folder chosen", "Nenhuma pasta escolhida"},
    {"Not usable", "Não serve"},
    {"Choosing...", "Escolhendo..."},
    {"Choose folder...", "Escolher pasta..."},
    {"The folder where your Septerra Core is installed (the GOG.com version): septerra.exe and its .db files. Maya runs that program; nothing leaves this device.",
     "A pasta onde o seu Septerra Core está instalado (a versão da GOG.com): o septerra.exe e os arquivos .db. O Maya roda esse programa; nada sai deste aparelho."},
    {"LAST SESSION", "ÚLTIMA SESSÃO"},
    {"\xC2\xB7  %s  \xC2\xB7  %s in all", "\xC2\xB7  %s  \xC2\xB7  %s no total"},
    {"First run: choose the game folder, then press Play. Your saves stay in the game folder.",
     "Primeira vez: escolha a pasta do jogo e toque em Jogar. Os seus saves ficam na pasta do jogo."},
    {"Playing for %s  \xC2\xB7  %.0f frames a second", "Jogando há %s  \xC2\xB7  %.0f quadros por segundo"},
    {"PICTURE", "IMAGEM"},
    {"Applied immediately. More in Settings.", "Vale na hora. Mais em Configurações."},
    {"Pixel", "Pixel"},
    {"Smooth", "Suave"},
    {"Sharp", "Nítido"},
    {"F10 or the controller's View button: this menu  \xC2\xB7  F11: full screen", "F10 ou o botão View do controle: este menu  \xC2\xB7  F11: tela cheia"},
    {"RESUME", "CONTINUAR"},
    {"Exit Maya?", "Sair do Maya?"},
    {"Progress since your last save in the game is lost.", "O progresso desde o último save no jogo será perdido."},
    {"Exit", "Sair"},
    {"Cancel", "Cancelar"},
    {"PLAY", "JOGAR"},
    // cheats
    {"BATTLE", "COMBATE"},
    {"On or off at any time, also in the middle of a fight.", "Liga e desliga a qualquer momento, até no meio de uma luta."},
    {"Full core charge", "Core sempre carregado"},
    {"The party's core gauge is always full in battle: every character can act at once, with level 3 skills.",
     "A barra de core do grupo fica sempre cheia em combate: todos agem na hora, com habilidades de nível 3."},
    {"Enemy status", "Status dos inimigos"},
    {"Shows the enemies' hit points and state over their heads.", "Mostra a vida e o estado dos inimigos sobre a cabeça deles."},
    {"Enemy line of sight", "Visão dos inimigos"},
    {"Shows where the enemies are looking: sneak past them, or pick your fights.", "Mostra para onde os inimigos olham: passe escondido ou escolha as suas lutas."},
    {"Hide text", "Esconder textos"},
    {"No dialogue boxes on screen: for clean screenshots. Remember to turn it off.", "Sem caixas de diálogo na tela: para capturas limpas. Lembre de desligar."},
    {"Game frame counter", "Contador de quadros do jogo"},
    {"The game's own frames-per-second counter.", "O contador de quadros por segundo do próprio jogo."},
    {"Cheats change the game only while they are on; saves made with them on work without them.",
     "As trapaças só mudam o jogo enquanto estão ligadas; saves feitos com elas funcionam sem elas."},
    // controls
    {"TOUCH", "TOQUE"},
    {"How a finger plays the mouse. The buttons beside the picture are the game's keys.", "Como o dedo faz o papel do mouse. Os botões ao lado da imagem são as teclas do jogo."},
    {"Show touch controls", "Mostrar controles de toque"},
    {"Off hides the buttons, for a controller.", "Desligado esconde os botões, para jogar com controle."},
    {"Pointer", "Ponteiro"},
    {"Direct: tap where to click, hold for a right click, drag to walk. Trackpad: slide to move the pointer, tap to click, two fingers for a right click.",
     "Direto: toque onde quer clicar, segure para o clique direito, arraste para andar. Trackpad: deslize para mover o ponteiro, toque para clicar, dois dedos para o clique direito."},
    {"Direct", "Direto"},
    {"Trackpad", "Trackpad"},
    {"Right click hold", "Segurar para clique direito"},
    {"How long to hold for a right click (Direct).", "Quanto tempo segurar para o clique direito (Direto)."},
    {"Pointer speed", "Velocidade do ponteiro"},
    {"Trackpad and controller sticks.", "Trackpad e analógicos do controle."},
    {"Button size", "Tamanho dos botões"},
    {"Opacity", "Opacidade"},
    {"Vibration", "Vibração"},
    {"A short click on each button and right click.", "Um toque curto a cada botão e clique direito."},
    {"CONTROLLER", "CONTROLE"},
    {"Xbox layout; other controllers by position. The sticks move the pointer.", "Layout do Xbox; outros controles pela posição. Os analógicos movem o ponteiro."},
    {"Left / right stick", "Analógico esquerdo / direito"},
    {"Move the pointer (LT held: slow and precise, RT held: fast)", "Movem o ponteiro (LT segurado: lento e preciso, RT segurado: rápido)"},
    {"Left click (select, walk, talk)", "Clique esquerdo (selecionar, andar, falar)"},
    {"Right click (look, cancel)", "Clique direito (examinar, cancelar)"},
    {"Esc (skip, back)", "Esc (pular, voltar)"},
    {"Party subscreens: stats, skills, cards, items, equipment (Space)", "Telas do grupo: atributos, habilidades, cartas, itens, equipamento (Espaço)"},
    {"LB / RB / L3", "LB / RB / L3"},
    {"Party members 1 / 2 / 3 (Q / A / Y)", "Membros do grupo 1 / 2 / 3 (Q / A / Y)"},
    {"D-pad", "Direcional"},
    {"In the subscreens and in battle: Skill / Card / Item / Equip (W / E / R / T)", "Nas telas do grupo e em combate: Habilidade / Carta / Item / Equipamento (W / E / R / T)"},
    {"Enter", "Enter"},
    {"The game's options (X)", "Opções do jogo: salvar, carregar (X)"},
    {"This menu", "Este menu"},
    {"Stick dead zone", "Zona morta dos analógicos"},
    {"KEYBOARD AND MOUSE", "TECLADO E MOUSE"},
    {"As in the original game (septerra.ini in the game folder lists its keys).", "Como no jogo original (o septerra.ini na pasta do jogo lista as teclas)."},
    {"Left click", "Clique esquerdo"},
    {"Select, walk, talk, attack", "Selecionar, andar, falar, atacar"},
    {"Right click", "Clique direito"},
    {"Look at, cancel", "Examinar, cancelar"},
    {"Party members 1 / 2 / 3", "Membros do grupo 1 / 2 / 3"},
    {"Space", "Espaço"},
    {"Party subscreens (stats, skills, cards, items, equipment)", "Telas do grupo (atributos, habilidades, cartas, itens, equipamento)"},
    {"In the subscreens and in battle: Skill / Card / Item / Equip", "Nas telas do grupo e em combate: Habilidade / Carta / Item / Equipamento"},
    {"Explore / map", "Exploração / mapa"},
    {"Flee from battle, form the party", "Fugir do combate, formar o grupo"},
    {"Exit / the game's options (save, load)", "Sair / opções do jogo (salvar, carregar)"},
    {"Skip, back", "Pular, voltar"},
    {"This menu (the game pauses)", "Este menu (o jogo pausa)"},
    {"F11, Alt+Enter", "F11, Alt+Enter"},
    {"Full screen", "Tela cheia"},
    // settings
    {"LANGUAGE", "IDIOMA"},
    {"Menu language", "Idioma do menu"},
    {"Maya's menus and buttons. The game's own text stays in English.", "Menus e botões do Maya. O texto do próprio jogo continua em inglês."},
    {"System", "Sistema"},
    {"Filter", "Filtro"},
    {"Pixel: sharp pixels. Smooth: softened. Sharp: crisp, without uneven pixels. FSR: AMD FidelityFX Super Resolution, up to the screen's resolution (HD, Full HD and more). xBR: smooth edges. CRT: an old monitor's scanlines.",
     "Pixel: pixels marcados. Suave: suavizado. Nítido: definido, sem pixels desiguais. FSR: AMD FidelityFX Super Resolution, até a resolução da tela (HD, Full HD e mais). xBR: bordas suaves. CRT: as linhas de um monitor antigo."},
    {"Not available on this device: %s. Sharp is used instead.", "Indisponível neste aparelho: %s. Usando Nítido no lugar."},
    {"FSR sharpness", "Nitidez do FSR"},
    {"CRT strength", "Intensidade do CRT"},
    {"Shape", "Formato"},
    {"4:3 as the game was made, or the whole screen.", "4:3 como o jogo foi feito, ou a tela inteira."},
    {"Stretch", "Esticar"},
    {"F11 or Alt+Enter also switch it.", "F11 ou Alt+Enter também alternam."},
    {"Window size", "Tamanho da janela"},
    {"640 x 480 times this, when not in full screen.", "640 x 480 vezes isto, fora da tela cheia."},
    {"V-Sync", "V-Sync"},
    {"Smooth motion; off lowers the delay a little.", "Movimento suave; desligado reduz um pouco o atraso."},
    {"Frame counter", "Contador de quadros"},
    {"Maya's frames per second, top left.", "Quadros por segundo do Maya, no canto superior esquerdo."},
    {"SOUND", "SOM"},
    {"Volume", "Volume"},
    {"Sound effects", "Efeitos sonoros"},
    {"Takes effect at the next start of the game.", "Vale a partir da próxima vez que o jogo iniciar."},
    {"Ambient sounds", "Sons do ambiente"},
    {"Sounds placed in the scenes (water, machines...). Next start.", "Sons espalhados pelos cenários (água, máquinas...). Na próxima vez."},
    {"GAME", "JOGO"},
    {"Run by default", "Correr por padrão"},
    {"The party runs instead of walking. Next start.", "O grupo corre em vez de andar. Na próxima vez."},
    {"Movies", "Vídeos"},
    {"The game's movies. A key, a click or a tap skips one. Next start.", "Os vídeos do jogo. Uma tecla, um clique ou um toque pula o vídeo. Na próxima vez."},
    {"Opening movies", "Vídeos de abertura"},
    {"The logos and the opening movie when the game starts. Next start.", "Os logotipos e o vídeo de abertura quando o jogo inicia. Na próxima vez."},
    // about
    {"version %s  \xC2\xB7  Septerra Core (Windows 1.04) on Android and Windows", "versão %s  \xC2\xB7  Septerra Core (Windows 1.04) no Android e no Windows"},
    {"Free and open source. Runs your own copy of Septerra Core on Android and Windows: the original program, unchanged, on Maya's own x86 interpreter. Everything stays on your device.",
     "Livre e de código aberto. Roda a sua cópia do Septerra Core no Android e no Windows: o programa original, sem alterações, no interpretador x86 do próprio Maya. Tudo fica no seu aparelho."},
    {"DEVELOPER", "DESENVOLVEDOR"},
    {"Full Stack Developer", "Desenvolvedor Full Stack"},
    {"Full Stack developer focused on React, Node, Kotlin and SQL/NoSQL databases. Founder of AR Software Development, a software house that builds polished web systems, mobile apps, automations and MVPs.",
     "Desenvolvedor Full Stack focado em React, Node, Kotlin e bancos SQL/NoSQL. Fundador da AR Software Development, software house que cria sistemas web, apps mobile, automações e MVPs bem acabados."},
    {"Portfolio", "Portfólio"},
    {"AR Software Development", "AR Software Development"},
    {"I want an app like this", "Quero um app assim"},
    {"BUILT ON", "FEITO COM"},
    {"The Windows functions the game calls come from SR-Septerra by Roman Pauer (MIT). Also SDL 3 (zlib), Dear ImGui (MIT), minimp3 (CC0), AMD FSR 1 (MIT) and xBR (MIT). See THIRD_PARTY_NOTICES in the source.",
     "As funções do Windows que o jogo chama vêm do SR-Septerra, de Roman Pauer (MIT). Também SDL 3 (zlib), Dear ImGui (MIT), minimp3 (CC0), AMD FSR 1 (MIT) e xBR (MIT). Veja THIRD_PARTY_NOTICES no código-fonte."},
    {"RESPONSIBLE USE", "USO RESPONSÁVEL"},
    {"Maya is an independent project, not affiliated with Valkyrie Studios, TopWare Interactive or GOG.com. It contains no game code or data: play only your own copy of Septerra Core. Septerra Core is a trademark of its owners.",
     "O Maya é um projeto independente, sem vínculo com Valkyrie Studios, TopWare Interactive ou GOG.com. Não contém código nem dados do jogo: jogue apenas a sua própria cópia do Septerra Core. Septerra Core é marca registrada dos seus donos."},
    {"Made with", "Feito com"},
    {"in Brazil", "no Brasil"},
    // folder browser
    {"CHOOSE THE GAME FOLDER", "ESCOLHA A PASTA DO JOGO"},
    {"The folder with septerra.exe and the .db files of your Septerra Core (copy it from your PC, from the GOG.com installation).",
     "A pasta com o septerra.exe e os arquivos .db do seu Septerra Core (copie do seu PC, da instalação da GOG.com)."},
    {"Maya needs permission to read files to open the game folder in your storage.", "O Maya precisa de permissão para ler arquivos e abrir a pasta do jogo no armazenamento."},
    {"Allow access to files", "Permitir acesso aos arquivos"},
    {"Turn on \"Allow access to manage all files\" for Maya, then come back.", "Ative \"Permitir acesso para gerenciar todos os arquivos\" para o Maya e volte aqui."},
    {"Up", "Acima"},
    {"Storage", "Armazenamento"},
    {"Download", "Download"},
    {"Use this folder", "Usar esta pasta"},
    {"No septerra.exe here: open the game's folder.", "Não há septerra.exe aqui: abra a pasta do jogo."},
    {"No folders here.", "Nenhuma pasta aqui."},
    {"Nothing to show yet.", "Nada para mostrar ainda."},
    // sidebar
    {"Controller ready", "Controle pronto"},
    {"Pair a Bluetooth controller any time", "Pareie um controle Bluetooth quando quiser"},
    {"Back: return to game", "Voltar: retorna ao jogo"},
    {"Back / Menu: menu in game", "Voltar / Menu: menu durante o jogo"},
    {"Connect a controller any time", "Conecte um controle quando quiser"},
    {"F10 / View: back to game", "F10 / View: volta ao jogo"},
    {"F10 / View: menu in game", "F10 / View: menu durante o jogo"},
    {"Game folder", "Pasta do jogo"},
    {"paused", "pausado"},
    {"ready", "pronto"},
    {"no game folder", "sem pasta do jogo"},
    {"Home", "Início"},
    {"Cheats", "Trapaças"},
    {"Controls", "Controles"},
    {"Settings", "Configurações"},
    {"About", "Sobre"},
    // app
    {"Choose the folder of your Septerra Core installation.", "Escolha a pasta da instalação do seu Septerra Core."},
    {"Could not start the game: ", "Não foi possível iniciar o jogo: "},
    {"needs Vulkan; the renderer here is ", "precisa de Vulkan; o renderizador aqui é "},
    {"Controller connected: ", "Controle conectado: "},
    {"Controller disconnected", "Controle desconectado"},
    // touch buttons
    {"R-CLICK", "CLIQUE DIR."},
    {"next tap", "próx. toque"},
    {"SKILL", "HABIL."},
    {"CARD", "CARTA"},
    {"ITEM", "ITEM"},
    {"EQUIP", "EQUIP."},
    {"FLEE", "FUGIR"},
    {"OPTIONS", "OPÇÕES"},
    {"PARTY", "GRUPO"},
    {"MAP", "MAPA"},
};

bool g_pt = false;

const std::unordered_map<std::string_view, const char*>& table() {
    static const std::unordered_map<std::string_view, const char*> t = [] {
        std::unordered_map<std::string_view, const char*> m;
        for (const Pair& p : kPt) m.emplace(p.en, p.pt);
        return m;
    }();
    return t;
}

bool system_is_portuguese() {
    int n = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&n);
    bool pt = false;
    if (locales && n > 0 && locales[0] && locales[0]->language) pt = std::strcmp(locales[0]->language, "pt") == 0;
    SDL_free(locales);
    return pt;
}

}  // namespace

void set_language(int lang) {
    g_pt = lang == LANG_PT || (lang == LANG_AUTO && system_is_portuguese());
}

bool portuguese() { return g_pt; }

const char* tr(const char* en) {
    if (!g_pt || !en || !*en) return en;
    const auto& t = table();
    auto it = t.find(en);
    return it == t.end() ? en : it->second;
}

}  // namespace maya
