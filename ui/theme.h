#ifndef THEME_H
#define THEME_H

#include <QColor>
#include <QString>

class QApplication;

namespace Theme {

QColor background();
QColor surface();
QColor surfaceAlt();
QColor border();
QColor text();
QColor mutedText();
QColor primary();
QColor primaryHover();
QColor focus();
QColor danger();
QColor warning();
QColor success();
QColor info();
QColor accent();
QColor dangerSurface();
QColor warningSurface();
QColor primarySurface();
QColor successSurface();
QColor sceneBackground();
QColor sceneCell();
QColor sceneKeyCell();
QColor sceneRefCell();
QColor sceneBorder();

void install(QApplication &app);
bool reducedMotion();
QString darkRichText(const QString &html);

}  // namespace Theme

#endif  // THEME_H
