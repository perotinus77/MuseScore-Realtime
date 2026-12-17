/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2021 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "vstpluginsscanner.h"

#include "vst/vsttypes.h"

#ifdef Q_OS_MACOS
#include "platform/macos/macosvstmodulepaths.h"
#endif

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include "log.h"

using namespace muse;
using namespace muse::vst;

/**
 * @brief Scanning for plugins in the default VST locations, considering the current architecture (i386, x86_64, arm, etc.)
 * @see https://developer.steinberg.help/pages/viewpage.action?pageId=9798275
 **/
namespace muse::vst {
static std::set<io::path_t> pluginPathsFromDefaultLocation()
{
    std::set<io::path_t> result;

    try {
#ifdef Q_OS_MACOS
        const io::paths_t paths = MacOSVstModulePaths::getModulePaths();
        result.insert(paths.begin(), paths.end());
#else
        PluginModule::PathList paths = PluginModule::getModulePaths();
        for (const std::string& path : paths) {
            result.insert(path);
        }
#endif
    } catch (...) {
        LOGE() << "Unable to get module paths";
    }

    return result;
}
}

io::paths_t VstPluginsScanner::scanPlugins() const
{
    TRACEFUNC;

    std::set<io::path_t> unique = pluginPathsFromDefaultLocation();
    io::paths_t searchDirs = configuration()->userVstDirectories();
#ifdef Q_OS_LINUX
    searchDirs.push_back(io::path_t(QDir::homePath() + "/VST3"));
    searchDirs.push_back(io::path_t(QDir::homePath() + "/.vst3"));
    searchDirs.push_back(io::path_t("/usr/lib64/vst3"));
    searchDirs.push_back(io::path_t("/usr/lib/vst3"));
    searchDirs.push_back(io::path_t("/usr/local/lib64/vst3"));
    searchDirs.push_back(io::path_t("/usr/local/lib/vst3"));
#endif
    std::set<io::path_t> custom = pluginPathsFromCustomLocations(searchDirs);
    unique.insert(custom.begin(), custom.end());

    return { unique.begin(), unique.end() };
}

std::set<io::path_t> VstPluginsScanner::pluginPathsFromCustomLocations(const io::paths_t& customPaths) const
{
    std::set<io::path_t> result;

    for (const io::path_t& path : customPaths) {
        const QString rootStr = path.toQString();
        if (rootStr.isEmpty() || !QFileInfo::exists(rootStr)) {
            continue;
        }

        QDirIterator it(rootStr, QStringList() << "*.vst3", QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString entry = it.next();
            if (QFileInfo(entry).path().contains(".vst3")) {
                continue;
            }
            result.insert(io::path_t(entry));
        }
    }

    return result;
}
