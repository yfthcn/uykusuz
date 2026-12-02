#include "LangCode.h"

#include <QRegularExpression>

namespace LangCode {

bool isValid(const QString &code)
{
    static const QRegularExpression re(QStringLiteral("\\A[a-z]{2,3}(_[A-Z]{2})?\\z"));
    return re.match(code).hasMatch();
}

}  // namespace LangCode
