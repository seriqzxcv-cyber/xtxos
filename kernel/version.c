#include "version.h"

static const char g_release_notes[] =
    "XTXOS 0.2 — обновление\n"
    "\n"
    "Пакеты:\n"
    "  • репозитории main и extra, 12 пакетов с настоящими файлами;\n"
    "  • зависимости с версиями, конфликты, essential-пакеты;\n"
    "  • apt/apt-get, upgrade, autoremove, verify/fix по CRC;\n"
    "  • download, reinstall, hold/unhold и кэш /var/cache/pkg.\n"
    "\n"
    "Приложения:\n"
    "  • «Пакеты»: поиск, фильтры, карточка пакета и прогресс;\n"
    "  • «Текстовый редактор»: нумерация строк и поиск по Ctrl+F;\n"
    "  • «Календарь» и «Задачи»: дата и список дел в RAM-ФС;\n"
    "  • «Центр обновлений»: заметки, проверка, кэш и установка.\n"
    "\n"
    "Консоль и GUI:\n"
    "  • ver, notes, update, tree, history, Tab-дополнение команд;\n"
    "  • Ctrl+Alt+стрелки привязывают окно к половине экрана;\n"
    "  • док расширен до 12 приложений, стек вынесен из .bss.\n";

const char *xtx_release_notes(void)
{
    return g_release_notes;
}
