#include "version.h"

static const char g_release_notes[] =
    "XTXOS 0.3 — обновление\n"
    "\n"
    "Пользователи и права:\n"
    "  • cuda (sudo) запускает команды от root по паролю;\n"
    "  • useradd с запросом пароля, userdel, passwd, su, whoami, id;\n"
    "  • root и обычные пользователи, права на файлы, /etc/shadow 0600.\n"
    "\n"
    "Пакеты:\n"
    "  • download, reinstall, hold/unhold, кэш /var/cache/pkg;\n"
    "  • upgrade --dry-run показывает план без изменений;\n"
    "  • pkg list --held и счётчик закреплённых пакетов;\n"
    "  • центр обновлений: статистику и список ожидающих обновлений.\n"
    "\n"
    "Приложения:\n"
    "  • «Заметки»: несколько записок с автосохранением в RAM-ФС;\n"
    "  • «Змея»: небольшая игра с управлением стрелками;\n"
    "  • редактор с нумерацией строк и поиском по Ctrl+F;\n"
    "  • «Задачи» и «Календарь» в новом доке на 14 приложений.\n"
    "\n"
    "Консоль и GUI:\n"
    "  • Tab дополнит и команду, и подкоманду pkg;\n"
    "  • Alt+Tab переключает окна, Ctrl+Alt+стрелки — привязка;\n"
    "  • .bss вынесен выше 1 МиБ, вне окна VGA 0xA0000-0xBFFFF.\n";

const char *xtx_release_notes(void)
{
    return g_release_notes;
}
