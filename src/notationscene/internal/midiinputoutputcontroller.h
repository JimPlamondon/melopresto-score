/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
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

#pragma once

#include "async/asyncable.h"
#include "context/iglobalcontext.h"
#include "midi/imidiconfiguration.h"
#include "midi/imidiinport.h"
#include "midi/imidioutport.h"
#include "midiremote/imidiremote.h"
#include "modularity/ioc.h"
#include "notation/inotationconfiguration.h"
#include "notation/inotationmidiinput.h"
#include <QElapsedTimer>
#include <QHostAddress>
#include <QTimer>
#include <QUdpSocket>
#include <deque>
#include <map>

namespace mu::notation {
class MidiInputOutputController : public muse::async::Asyncable, public muse::Contextable
{
    muse::GlobalInject<INotationConfiguration> configuration;
    muse::GlobalInject<muse::midi::IMidiConfiguration> midiConfiguration;
    muse::ContextInject<muse::midi::IMidiInPort> midiInPort = { this };
    muse::ContextInject<muse::midi::IMidiOutPort> midiOutPort = { this };
    muse::ContextInject<muse::midiremote::IMidiRemote> midiRemote  = { this };
    muse::ContextInject<context::IGlobalContext> globalContext = { this };

public:

    MidiInputOutputController(const muse::modularity::ContextPtr& iocCtx)
        : muse::Contextable(iocCtx)
    {
    }

    void init();

private:
    void checkInputConnection();
    void checkOutputConnection();

    void checkConnection(const muse::midi::MidiDeviceID& preferredDeviceId, const muse::midi::MidiDeviceID& currentDeviceId,
                         const muse::midi::MidiDeviceList& availableDevices, const std::function<muse::Ret(
                                                                                                     const
                                                                                                     muse
                                                                                                     ::midi::MidiDeviceID&)>&
                         connectCallback);

    void onMidiEventReceived(const muse::midi::tick_t tick, const muse::midi::Event& event);

    muse::midi::MidiDeviceID firstAvailableDeviceId(const muse::midi::MidiDeviceList& devices) const;

    void startNativeLink();
    void receiveNativeDatagram();
    void nativeLinkTick();
    void resetNativeLink(const QString& reason, bool notify = true);
    void establishNativeLink();
    bool deliverNativeUmp(const QByteArray& bytes);
    void sendNativeCommand(int code, int data = 0, const QByteArray& payload = {});
    void sendNativeUmp(const QByteArray& bytes);
    void nativeLinkError(const QString& message);

    struct UmpCommand {
        quint16 sequence = 0;
        QByteArray payload;
    };
    QUdpSocket m_nativeSocket;
    QTimer m_nativeTimer;
    QElapsedTimer m_nativeClock;
    QHostAddress m_nativePeerAddress;
    quint16 m_nativePeerPort = 0;
    quint64 m_nativeGeneration = 0;
    quint64 m_nativeHandle = 0;
    quint16 m_nativeNextReceive = 0;
    quint16 m_nativeNextSend = 0;
    qint64 m_nativeLastReceived = 0;
    qint64 m_nativeLastSent = 0;
    qint64 m_nativeGapSince = -1;
    std::map<quint16, QByteArray> m_nativePending;
    std::map<quint16, QByteArray> m_nativeRecent;
    std::deque<quint16> m_nativeRecentOrder;
    std::deque<UmpCommand> m_nativeSentHistory;
    INotationMidiInputPtr m_nativeNotationInput;
};
}
