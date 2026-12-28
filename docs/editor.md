# GoldNav 1.8 · Редактор навигации / Navigation editor

## Русский

Установите оба модуля версии 1.8, включите FakeMeta и добавьте `goldnav_editor.amxx` в plugins.ini. Дождитесь готовности сетки. Администратор с флагом `ADMIN_RCON` вводит `gn_edit on` в консоли клиента. Одновременно редактировать карту может один игрок. Подсветку видит только он.

Наведите прицел на пол в пределах 1024 юнитов. Белый цвет обозначает прицел, золотой — выбранную точку, зелёный — связи, красный — запрет.

| Команда | Действие |
| --- | --- |
| `gn_edit select` | Запомнить исходную точку под прицелом |
| `gn_edit add`, `delete` | Добавить узел под прицелом или отключить узел вместе со связями |
| `gn_edit move` | Перенести выбранный узел в свободное место под прицелом. Заново задайте связи |
| `gn_edit link`, `unlink` | Соединить или разъединить выбранную и указанную соседние ячейки. Проход проверяется в обоих направлениях |
| `gn_edit duck`, `stand` | Ограничить проход приседом или разрешить полный рост при достаточном просвете |
| `gn_edit block 48`, `resize 64`, `unblock` | Добавить, изменить или удалить запретную сферу. Для изменения наведитесь внутрь сферы |
| `gn_edit undo`, `discard` | Отменить последнюю операцию или вернуться к сохранённым правкам |
| `gn_edit save`, `load` | Записать правки на сервер или перечитать файл |
| `gn_edit off` | Завершить сеанс с отменой несохранённых изменений |

Например, наведитесь на опасный участок, выполните `gn_edit block 48`, проверьте маршрут и сохраните его командой `gn_edit save`. На следующем запуске сервер применит совместимый файл `cstrike/addons/goldnav/edits/<map>.gne`. Проверяются контрольные суммы BSP и данных, версия формата и размер ячейки. Редактируется слой 32×32. Лимиты на карту — 256 записей операций и 32 запретные сферы радиусом 4–1024 юнита.

## English

Install both 1.8 modules, enable FakeMeta and load `goldnav_editor.amxx` in plugins.ini. Once the mesh is ready, run `gn_edit on` as an administrator with ADMIN_RCON. One admin edits at a time. Only that player sees the preview. Aim at the floor within 1024 units. White marks the aim point, gold the selection, green the links and red the exclusions.

Use `gn_edit` before each command. Use `add` or `delete` at the crosshair. Use `select` first, then aim at a free cell for `move` or a neighboring cell for `link` or `unlink`. Reconnect moved nodes. Links require two-way clearance. Use `duck` or `stand` to control standing clearance. Try `block 48`, aim inside the sphere for `resize 64` or `unblock`, then check the route. Use `undo` for the last edit, `save` to persist, `load` to reload and `discard` to restore saved edits. Save before `off` or disconnecting.

The server automatically loads compatible files from `cstrike/addons/goldnav/edits/<map>.gne`. Validation covers the BSP checksum, payload checksum, format version and cell size. The editor targets the 32×32 layer with up to 256 operations and 32 blocked spheres of radius 4–1024 per map.
