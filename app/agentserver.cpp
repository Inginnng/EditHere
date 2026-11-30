#include "agentserver.h"
#include "agentprotocol.h"
#include "controller.h"
#include "localauth.h"
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>
#include <memory>
#include <utility>
namespace h2d {
AgentServer::AgentServer(Controller &controller, const QByteArray &token, QObject *parent) : QLocalServer(parent), token_(token) {
    setSocketOptions(QLocalServer::UserAccessOption);
    connect(this, &QLocalServer::newConnection, this, [this, &controller] {
        while (auto socket = nextPendingConnection()) {
            if (!ipcPeerError(*socket, true).isEmpty()) { socket->abort(); socket->deleteLater(); continue; }
            socket->setReadBufferSize(MaxAgentMessageBytes + 4);
            struct State { QByteArray bytes; bool received = false; QString session; };
            auto state = std::make_shared<State>();
            auto deadline = new QTimer(socket);
            deadline->setSingleShot(true);
            deadline->start(5000);
            auto reply = [socket](const QJsonObject &message) {
                socket->write(encodeAgentMessage(message));
                socket->disconnectFromServer();
            };
            connect(deadline, &QTimer::timeout, socket, [reply] { reply(agentError("timeout", "IPC request was not completed within 5 seconds.")); });
            auto cancelDisconnected = [state, &controller] {
                const auto session = std::exchange(state->session, {});
                if (!session.isEmpty())
                    controller.cancelAgentSession(session, "cancelled", "Agent disconnected. Your edits remain in EditHere.", "disconnected");
            };
            connect(socket, &QLocalSocket::disconnected, socket, [socket, cancelDisconnected] {
                cancelDisconnected();
                socket->deleteLater();
            });
            connect(socket, &QLocalSocket::readyRead, socket, [this, socket, state, deadline, reply, cancelDisconnected, &controller] {
                if (state->received) { socket->readAll(); return; }
                state->bytes += socket->readAll();
                QJsonObject request;
                QString error;
                const auto framing = takeAgentMessage(state->bytes, request, error);
                if (framing == AgentFrameState::Incomplete) return;
                deadline->stop();
                state->received = true;
                if (framing == AgentFrameState::Invalid || !state->bytes.isEmpty()) {
                    reply(agentError("protocol_error", error.isEmpty() ? "Expected one request per connection." : error));
                    return;
                }
                if (request["protocol"].toInt() != 1) {
                    reply(agentError("protocol_error", "Unsupported IPC protocol."));
                    return;
                }
                if (!ipcTokenMatches(token_, request["token"].toString())) {
                    reply(agentError("authentication_required", "A valid IPC credential for this desktop session is required."));
                    return;
                }
                const QPointer<QLocalSocket> connection(socket);
                const auto response = controller.handleAgentRequest(request);
                if (!response["pending"].toBool()) {
                    if (connection && connection->state() == QLocalSocket::ConnectedState) reply(response);
                    return;
                }
                state->session = response["session"].toString();
                if (!connection || connection->state() != QLocalSocket::ConnectedState) {
                    cancelDisconnected();
                    return;
                }
                connect(&controller, &Controller::agentSessionFinished, socket, [state, reply](const QString &id, const QJsonObject &result) {
                    if (id != state->session) return;
                    state->session.clear();
                    reply(result);
                });
            });
        }
    });
}
bool AgentServer::start() {
    if (token_.size() != 64 || !ipcServerPolicyError().isEmpty() || !validateIpcDirectory().isEmpty()) return false;
    const auto name = agentServerName();
    QLocalServer::removeServer(name);
    return listen(name);
}
} // namespace h2d
