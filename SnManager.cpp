#include "SnManager.h"
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QMutexLocker>
#include <QRegExp>

SnManager::SnManager(QObject *parent) : QObject(parent)
{
}

SnManager::~SnManager()
{
    clearData();
}

QString extractDigits(const QString &input) {
    QString result;
    for (const QChar &ch : input) {
        if (ch.isDigit()) {
            result.append(ch);
        }
    }
    return result;
}

// 加载数据文件
bool SnManager::loadData(const QString &filePath)
{
    QMutexLocker locker(&m_mutex);

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "SNManager: 无法打开文件" << filePath;
        return false;
    }

    m_dataMap.clear();

    QTextStream in(&file);

    // 【关键修复1】 启用自动 Unicode 检测，自动去除 BOM 头
    in.setAutoDetectUnicode(true);

    int loadedCount = 0;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        // 【关键修复2】 兼容逗号、分号、制表符、空格作为分隔符
        // 使用正则分割，防止 CSV 格式不标准
        QStringList parts = line.split(QRegExp("[,;\\t\\s]+"), QString::SkipEmptyParts);

        if (parts.size() >= 1) {
            // 【关键修复3】 存入 Map 前，对 Key (IMSI) 进行清洗，只保留数字
            // 这样能过滤掉 BOM、引号、意外的字母前缀
            QString imsiRaw = parts[0];
            QString imsiKey = extractDigits(imsiRaw);

            // 如果清洗后为空（比如读到了纯表头 "IMSI"），则跳过
            if (imsiKey.isEmpty()) continue;

            QString snVal = "";
            if (parts.size() >= 2) {
                snVal = parts[1].trimmed();
            }

            // 存入 Map
            m_dataMap.insert(imsiKey, snVal);
            loadedCount++;
        }
    }

    file.close();
    qDebug() << "SNManager: 数据加载完成，共" << loadedCount << "条 (已自动清洗非数字字符)";
    return true;
}
// 核心校验函数
bool SnManager::checkIdentity(const QString &inputCode, QString &outSn)
{
    QMutexLocker locker(&m_mutex);

    // 【关键修复4】 校验时，同样把输入的内容清洗为纯数字再查表
    // 这样 串口读到的 "IMSI: 460..." 也能匹配上库里的 "460..."
    QString cleanInput = extractDigits(inputCode);

    if (cleanInput.isEmpty()) {
        outSn.clear();
        return false;
    }

    // 增加调试日志，方便你看清到底拿什么在查什么
    // qDebug() << "SNManager Check: Input=" << inputCode << " Clean=" << cleanInput;

    if (m_dataMap.contains(cleanInput)) {
        outSn = m_dataMap.value(cleanInput);
        return true;
    }

    outSn.clear();
    return false;
}

// 清空数据
void SnManager::clearData()
{
    QMutexLocker locker(&m_mutex);
    m_dataMap.clear();
}

// 获取数量
int SnManager::getDataCount() const
{
    QMutexLocker locker(&m_mutex);
    return m_dataMap.size();
}
