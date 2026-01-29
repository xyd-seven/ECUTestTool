#ifndef SNMANAGER_H
#define SNMANAGER_H

#include <QObject>
#include <QHash>
#include <QString>
#include <QMutex>

/**
 * @brief SN 管理器类 (单例模式)
 */
class SnManager : public QObject
{
    Q_OBJECT

public:
    explicit SnManager(QObject *parent = nullptr);
    ~SnManager();

    // [新增] 静态单例访问接口
    static SnManager* instance();

    bool loadData(const QString &filePath);
    bool checkIdentity(const QString &inputCode, QString &outSn);
    void clearData();
    int getDataCount() const;

private:
    // [新增] 静态单例指针
    static SnManager* m_instance;

    QHash<QString, QString> m_dataMap;
    mutable QMutex m_mutex;
};

#endif // SNMANAGER_H
