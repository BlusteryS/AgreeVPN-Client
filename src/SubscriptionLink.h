#pragma once
#include <QRegularExpression>
#include <QString>
#include <optional>

struct SubscriptionLink {
    QString token;
    bool family;

    // Personal links carry a 96-bit base64url token. Shared profiles use a
    // UUID without dashes and must never establish the owner's web session.
    static std::optional<SubscriptionLink> parse(const QString &input) {
        static const QRegularExpression pattern(
            R"(\A(?i:https://sub\.tindapp\.com)(?::443)?/([A-Za-z0-9_-]{16}|[a-f0-9]{32})/?\z)");
        auto match = pattern.match(input.trimmed());
        if (!match.hasMatch())
            return std::nullopt;
        return SubscriptionLink{match.captured(1), match.capturedLength(1) == 32};
    }
};
