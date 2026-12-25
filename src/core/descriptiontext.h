// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

namespace DescriptionText
{
/**
 * Joins lines that the packager broke at a fixed width, so that a narrow popup
 * can break them where it needs to. Paragraphs and list entries stay apart.
 */
QString reflow(const QString &text);
}
