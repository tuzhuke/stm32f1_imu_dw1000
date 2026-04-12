// -------------------------------------------------------------------------------------------------------------------
//
//  File: RTLSClient.cpp
//
//  Copyright 2016 (c) Decawave Ltd, Dublin, Ireland.
//
//  All rights reserved.
//
//  Author:
//
// -------------------------------------------------------------------------------------------------------------------

#include "RTLSClient.h"

#include "RTLSDisplayApplication.h"
#include "SerialConnection.h"
#include "trilateration.h"

#include <QTextStream>
#include <QDateTime>
#include <QThread>
#include <QFile>
#include <QDebug>
#include <math.h>
#include <QMessageBox>

#include <QDomDocument>
#include <QFile>

#define DEBUG_FILE 0

#define TOF_REPORT_LEN  (65)
#define TOF_REPORT_ARGS (12)

using namespace std;

#define nDim (2)
/**
* @brief RTLSDisplayApplication
*        Constructor, it consumes the data received over the COM port connection and sends the
*        processed data to the graphical display
* */
RTLSClient::RTLSClient(QObject *parent) :
    QObject(parent),
    _first(true),
    _useAutoPos (false),
    _file(NULL),
    _fileDbg(NULL)
{

    /*
    Filter Types
    0 - No Filtering
    1 - Moving Average
    2 - Moving Average excluding max and min
    */
    _locationFilterTypes << "None" << "Moving Average" << "Moving Avg. Ex";
    _usingFilter = 0;

    _graphicsWidgetReady = false ;
    _tagList.clear();

    //memset(&_ancArray, 0, MAX_NUM_ANCS*sizeof(anc_struct_t));
    _serial = NULL;

    _filterSize = FILTER_SIZE_SHORT ;

    for(int a0 = 0; a0 < MAX_NUM_ANCS; a0++)
    {
        for(int b0 = 0; b0 < MAX_NUM_ANCS; b0++)
        {
            _ancRangeValues[a0][b0] = 0;
            _ancRangeValuesAvg[a0][b0] = 0;
        }
    }

    _ancRangeLastSeq = 0x0;
    _ancRangeCount = 0;

    RTLSDisplayApplication::connectReady(this, "onReady()");
}

void RTLSClient::onReady()
{
    QObject::connect(RTLSDisplayApplication::serialConnection(), SIGNAL(serialOpened(QString, QString)),
                     this, SLOT(onConnected(QString, QString)));


}

void RTLSClient::onConnected(QString ver, QString conf)
{

    if(ver=="t"&&conf=="t")
    {
        qDebug()<<"tt==tt";

        //get tcp data
        m_Socket = RTLSDisplayApplication::serialConnection()->tcpSocket();
        //tcpnewData();
        connect(m_Socket,  SIGNAL(readyRead()), this, SLOT(tcpnewData()));
        return;
    }

    bool ok = true;
    int anchor = 0, chan = 2, mode = 0, addr = 0, addr1 = 0, m = 0;
    //tag or anchor, chan 2 or 5,

    _first = true;
    _version = ver ;
    _configuration = conf.toLocal8Bit().at(0);

    qDebug() << "configuration " << "0x"+QString::number(_configuration, 16);
    if(ok)
    {
        m = (_configuration & 6) >> 1;

        if(m & 0x1)
        {
            _filterSize = FILTER_SIZE ;
        }
        else
        {
            _filterSize = FILTER_SIZE_SHORT ;
        }

        if(_configuration & 0x8)
        {
            anchor = 1;
        }

        mode = (_configuration & 0x2) >> 1;

        if(_configuration & 0x4)
        {
            chan = 5 ;
        }

        addr1 = (_configuration & 0x70) >> 4;

        addr = ((addr1 >> 2) & 0x1) + (((addr1 >> 1) & 0x1) << 1) + ((addr1 & 0x1) << 2);
    }

    //write the header
    if(anchor)
    {
        _config = QString(":Conf:Anchor%1:%2:Chan%3\n").arg(addr).arg(mode).arg(chan);
        emit statusBarMessage(QString("DecaRangeRTLS Anchor ID%1 Mode %2").arg(addr).arg(m));
        qDebug() << QString("DecaRangeRTLS Anchor ID%1 Mode %2").arg(addr).arg(m);
#if 0
        if(addr & 0x3) //anchors 1, 2, and 3 don't support RTLS (only geo fencing)
        {
            QMessageBox::about(NULL, tr("COM"), QString("Connected to Anchor %1.\nRTLS is not supported, only Geo-fencing mode.").arg(addr));
        }
        else if (addr == 0x4)
        {
            QMessageBox::about(NULL, tr("COM"), QString("Connected to Listener.\nBoth RTLS and Geo-fencing modes are supported."));
        }
        else
        {
            QMessageBox::about(NULL, tr("COM"), QString("Connected to Anchor %1.\nBoth RTLS and Geo-fencing modes are supported.").arg(addr));
        }
#endif
    }
    else
    {
        _config = QString(":Conf:Tag%1:%2:Chan%3\n").arg(addr).arg(mode).arg(chan);
        emit statusBarMessage(QString("DecaRangeRTLS Tag ID%1 Mode %2").arg(addr).arg(m));
        qDebug() << QString("DecaRangeRTLS Tag ID%1 Mode %2").arg(addr).arg(m);
#if 0
        QMessageBox::about(NULL, tr("COM"), QString("Connected to Tag %1.").arg(addr));
#endif
    }
    //get pointer to Serial connection serial port pointer
    _serial = RTLSDisplayApplication::serialConnection()->serialPort();
    connect(_serial, SIGNAL(readyRead()), this, SLOT(newData()));
}


void RTLSClient::openLogFile(QString userfilename)
{
    QDateTime now = QDateTime::currentDateTime();

    _logFilePath = now.toString("yyyyMMdd_hhmmss")+"RTLS_log.txt";

    _first = true;

    _file = new QFile(_logFilePath);
#if (DEBUG_FILE==1)
    QString filenameDbg(now.toString("yyyyMMdd_hhmmss")+"RTLS_log_dbg.txt");
    _fileDbg = new QFile(filenameDbg);
    if (!_fileDbg->open(QFile::ReadWrite | QFile::Text))
    {
        qDebug(qPrintable(QString("Error: Cannot read file %1 %2").arg(filename).arg(_file->errorString())));
        //QMessageBox::critical(NULL, tr("Logfile Error"), QString("Cannot create file %1 %2\nPlease make sure ./Logs/ folder exists.").arg(filename).arg(_file->errorString()));
    }
#endif
    if (!_file->open(QFile::ReadWrite | QFile::Text))
    {
        qDebug(qPrintable(QString("Error: Cannot read file %1 %2").arg(_logFilePath).arg(_file->errorString())));
        QMessageBox::critical(NULL, tr("Logfile Error"), QString("Cannot create file %1 %2\nPlease make sure ./Logs/ folder exists.").arg(_logFilePath).arg(_file->errorString()));
    }
    else
    {
        QString nowstr = now.toString("T:hhmmsszzz:");
        QString s = QString("51UWB LogFile  时间：")+nowstr;
        if(_file)
        {
            QTextStream ts(_file);
            ts << s;
        }
    }
}

void RTLSClient::closeLogFile(void)
{
    if(_file)
    {
        _file->flush();
        _file->close();

        _file = NULL ;
    }

#if (DEBUG_FILE==1)
    if(_fileDbg)
    {
        _fileDbg->flush();
        _fileDbg->close();

        _fileDbg = NULL ;
    }
#endif
}

const QString &RTLSClient::getLogFilePath()
{
    return _logFilePath;
}

//initialise the tag reports strusture and add to the list
void RTLSClient::initialiseTagList(int id)
{
    tag_reports_t r;
    memset(&r, 0, sizeof(tag_reports_t));
    r.id = id;
    r.ready = false;
    r.filterReady = 0;
    r.rangeSeq = -1;
    memset(&r.rangeValue[0][0], -1, sizeof(r.rangeValue));
    _tagList.append(r);
}

int RTLSClient::ensureTagIndex(int id)
{
    int idx = 0;
    for(idx = 0; idx < _tagList.size(); idx++)
    {
        if(_tagList.at(idx).id == id)
        {
            return idx;
        }
    }

    initialiseTagList(id);
    return (_tagList.size() - 1);
}

//calculate average of last 10
double RTLSClient::process_ma(double *array, int idx)
{
    double sum = 0;
    int i, j;

    for(j=0, i=idx; j<_filterSize; i--, j++)
    {
        if(i < 0)
        {
            i = (HIS_LENGTH - 1);
        }
        sum += array[i];
    }
    return (sum / _filterSize);
}

//calculate average (of last 10) excluding min and max
double RTLSClient::process_me(double *array, int idx)
{
    double max, min, sum;
    int i, j;

    sum = max = min = array[idx];

    i=(idx--);

    if(i < 0)
    {
        i = (HIS_LENGTH - 1);
    }

    for(j=0; j<(_filterSize-1); i--, j++)
    {
        if(i < 0)
        {
            i = (HIS_LENGTH - 1);
        }
        if (array[i] > max)
        {
            max = array[i];
        }
        if (array[i] < min)
        {
            min = array[i];
        }
        sum += array[i];
    }

    sum = sum - max - min;

    return (sum / (_filterSize - 2));
}

void RTLSClient::updateTagStatistics(int i, double x, double y, double z)
//update the history array and the average
{
    QDateTime now = QDateTime::currentDateTime();
    QString nowstr = now.toString("T:hhmmsszzz:");
    int j = 0;
    int idx = _tagList.at(i).arr_idx;
    uint64_t id = _tagList.at(i).id;
    tag_reports_t rp = _tagList.at(i);
    double avDistanceXY = 0;
    double sum_std = 0;
    double DistanceXY[HIS_LENGTH];
    double DstCentreXY[HIS_LENGTH];
    double stdevXY = 0;

    rp.av_x = 0;
    rp.av_y = 0;
    rp.av_z = 0;


    for(j=0; j<HIS_LENGTH; j++)
    {
        rp.av_x += rp.x_arr[j];
        rp.av_y += rp.y_arr[j];
        rp.av_z += rp.z_arr[j];
    }

    rp.av_x /= HIS_LENGTH;
    rp.av_y /= HIS_LENGTH;
    rp.av_z /= HIS_LENGTH;

    for(j=0; j<HIS_LENGTH; j++)
    {
        DistanceXY[j] = sqrt((rp.x_arr[j] - rp.av_x)*(rp.x_arr[j] - rp.av_x) + (rp.y_arr[j] - rp.av_y)*(rp.y_arr[j] - rp.av_y));
    }

    for (j=0; j<HIS_LENGTH; j++)
    {
        avDistanceXY += DistanceXY[j]/HIS_LENGTH;
    }

    for(j=0; j<HIS_LENGTH; j++)
    {
        sum_std += (DistanceXY[j]-avDistanceXY)*(DistanceXY[j]-avDistanceXY);

    }

    stdevXY = sqrt(sum_std/HIS_LENGTH);

    vec2d sum_tempXY = {0, 0};
    vec2d CentrerXY = {0, 0};

    int counterXY = 0;

    for(j=0; j<HIS_LENGTH; j++)
    {
        if (DistanceXY[j] < stdevXY*2)
        {
            sum_tempXY.x += rp.x_arr[j];
            sum_tempXY.y += rp.y_arr[j];
            counterXY++;
        }

    }

    CentrerXY.x  = sum_tempXY.x/counterXY;
    CentrerXY.y  = sum_tempXY.y/counterXY;

    for(j=0; j<HIS_LENGTH; j++)
    {
        DstCentreXY[j] = sqrt((rp.x_arr[j] - CentrerXY.x)*(rp.x_arr[j] - CentrerXY.x) + (rp.y_arr[j] - CentrerXY.y)*(rp.y_arr[j] - CentrerXY.y));
    }

    r95Sort(DstCentreXY,0,HIS_LENGTH-1);

    rp.r95 = DstCentreXY[int(0.95*HIS_LENGTH)];

    //R95 = SQRT(meanErrx*meanErrx + meanErry*meanErry) + 2*SQRT(stdx*stdx+stdy*stdy)
    //rp.r95 = sqrt((rp.averr_x*rp.averr_x) + (rp.averr_y*rp.averr_y)) +
    //        2.0 * sqrt((rp.std_x*rp.std_x) + (rp.std_y*rp.std_y)) ;


    //update the value in the array
    rp.x_arr[idx] = x;
    rp.y_arr[idx] = y;
    rp.z_arr[idx] = z;

    rp.arr_idx++;
    //wrap the index
    if(rp.arr_idx >= HIS_LENGTH)
    {
        rp.arr_idx = 0;
        rp.ready = true;
        rp.filterReady = 1;
    }

    rp.count++;


    if(rp.filterReady > 0)
    {
        if(_usingFilter == 2)
        {
            rp.fx = process_me(rp.x_arr, idx);
            rp.fy = process_me(rp.y_arr, idx);
            rp.fz = process_me(rp.z_arr, idx);
        }
        else if (_usingFilter == 1)
        {
            rp.fx = process_ma(rp.x_arr, idx);
            rp.fy = process_ma(rp.y_arr, idx);
            rp.fz = process_ma(rp.z_arr, idx);
        }

        //qDebug() << rp.fx << rp.fy << rp.fz ;

        if(rp.filterReady == 1)
        {
            emit enableFiltering();
            rp.filterReady++;
        }
    }

    //update the list entry
    _tagList.replace(i, rp);

    if(rp.ready)
    {
        if(_graphicsWidgetReady)
        {
            emit tagStats(id, CentrerXY.x, CentrerXY.y, rp.av_z, rp.r95);
        }

        if(_file)
        {
            QString nowstr = now.toString("T:hhmmsszzz:");

            //log data to file
            QString s = nowstr + QString("  TAG ID:%1,Location Result: x:%2 y:%3 z:%4\n").arg(id).arg(rp.av_x).arg(rp.av_y).arg(rp.av_z);

            //QString s = nowstr + QString("TS:%1 avx:%2 avy:%3 avz:%4 r95:%5\n").arg(id).arg(rp.av_x).arg(rp.av_y).arg(rp.av_z).arg(rp.r95);
            QTextStream ts( _file );
            ts << s;
        }
        rp.ready = false;
    }
}
bool autopos;
void RTLSClient::setUseAutoPos(bool useAutoPos)
{
    _useAutoPos = useAutoPos;
    autopos = useAutoPos;
    return;
}

QStringList RTLSClient::getLocationFilters(void)
{
    return _locationFilterTypes;
}

/*
Filter Types
0 - No Filtering
1 - Moving Average
2 - Moving Average excluding max and min
3 - Kalman Filter
*/
typedef unsigned char   uint8;         /* Unsigned  8 bit quantity     */
typedef signed   char   int8;          /* Signed    8 bit quantity     */
typedef unsigned short  uint16;        /* Unsigned  16 bit quantity    */
typedef signed   short  int16;         /* Signed    16 bit quantity    */
#define frame_length 100
uint8_t frame[frame_length];
QDateTime Lasttime = QDateTime::currentDateTime();
void RTLSClient::ProcessData(void)
{
    uint8_t frame_type,TAG_ID,seq;
    uint16  range[4],lnum;
    frame_type = frame[0];
    TAG_ID = frame[1];
    lnum = frame[2]|frame[3]<<8;
    seq = lnum&0xff;

    if(frame_type==1)
    {
        range[0]=frame[6]|frame[7]<<8;
        range[1]=frame[8]|frame[9]<<8;
        range[2]=frame[10]|frame[11]<<8;
        range[0] = range[0]*10;
        range[1] = range[1]*10;
        range[2] = range[2]*10;
        if(_useAutoPos) //if Anchor auto positioning is enabled then process Anchor-Anchor TWR data
        {
            processAnchRangeReport(0, 1, range[0], lnum, seq);
            processAnchRangeReport(0, 2, range[1], lnum, seq);
            processAnchRangeReport(1, 2, range[2], lnum, seq);
        }
    }
    else if(frame_type == 2)
    {
        const int tagIdx = ensureTagIndex(TAG_ID);
        tag_reports_t rp = _tagList.at(tagIdx);

        range[0]=frame[4]|frame[5]<<8;
        range[1]=frame[6]|frame[7]<<8;
        range[2]=frame[8]|frame[9]<<8;
        range[3]=frame[10]|frame[11]<<8;
        rp.latestRange[0] = range[0] * 10;
        rp.latestRange[1] = range[1] * 10;
        rp.latestRange[2] = range[2] * 10;
        rp.latestRange[3] = range[3] * 10;

        QDateTime Nowtime = QDateTime::currentDateTime();

        qint64 diffMilliseconds = Lasttime.msecsTo(Nowtime); // 毫秒差
        double diffSeconds = diffMilliseconds / 1000.0; // 转换为秒


        // 计算频率
        double frequency = (diffSeconds > 0) ? (1 / diffSeconds) : 0.0; // Hz
        qDebug() << "时间差（毫秒）:" << diffMilliseconds;
        qDebug() << "频率 (Hz):" << frequency;

         Lasttime = Nowtime;
        QString s =  QString(" RAW Distance Tagid: %1, anthor0: %2 m  anthor1: %3 m  anthor2: %4 m anthor3: %5 m ")
            .arg(TAG_ID)
            .arg(QString::number(range[0] / 100.0, 'f', 2))
            .arg(QString::number(range[1] / 100.0, 'f', 2))
            .arg(QString::number(range[2] / 100.0, 'f', 2))
            .arg(QString::number(range[3] / 100.0, 'f', 2));

        qDebug()<<s;
        if(_file)
        {
            QTextStream ts(_file);
            ts << s;
        }
        if(frame[12] == 's')
        {
            qDebug()<<"imu detection not move";
            rp.imuMoved = false;
        }
        else if(frame[12] == 'm')
        {
            qDebug()<<" imu detection moved";
            rp.imuMoved = true;
        }

        _tagList.replace(tagIdx, rp);

        processTagRangeReport(0, TAG_ID, range[0]*10, lnum, seq);
        processTagRangeReport(1, TAG_ID, range[1]*10, lnum, seq);
        processTagRangeReport(2, TAG_ID, range[2]*10, lnum, seq);
        processTagRangeReport(3, TAG_ID, range[3]*10, lnum, seq);
        trilaterateTag(TAG_ID, seq);
    }
}
void RTLSClient::setLocationFilter(int filter)
{
    _usingFilter = filter ;
}


#define cache_len 1024
uint8 cache[1029];

#define data_len 13

void RTLSClient::raw_data_process(QByteArray data)
{
    int length = data.length();
    uint8 tmp,i;
    static uint16 store_pos=0,read_pos=0,data_pos,usart_state=0;

    QByteArray hexData = data.toHex(); // 转换为十六进制字符串

       QString hexStr;
       for (int i = 0; i < hexData.size(); i += 2) {
           hexStr += hexData.mid(i, 2) + " "; // 每两个字符加一个空格
       }
       hexStr = hexStr.trimmed(); // 去掉最后一个空格

       qDebug() << "Hex values:" << hexStr;
    for(i=0; i<length; i++)
    {
        cache[store_pos++]=data[i];
        if(store_pos>cache_len)
        {
            store_pos = 0;
        }
    }
    while(store_pos!=read_pos)
    {
        tmp = cache[read_pos++];
        if(read_pos>cache_len)
        {
            read_pos=0;
        }
        switch(usart_state)
        {
            case 0:
                if(tmp=='m')
                    usart_state=1;
                break;
            case 1:
                if(tmp=='r')
                {
                    usart_state=2;
                    data_pos =0;
                    qDebug()<<"Only UWB mode!";
                }
                break;
            case 2:
            //mri -->imu +uwb
            if(tmp=='i')
            {
                usart_state=3;
                data_pos =0;
                qDebug()<<" UWB+IMU mode!";
            }
            else //mr -->only uwb
            {
                //Not IMU data
                frame[data_pos++]=tmp;
                if(data_pos>11)
                {
                    usart_state = 0;
                    ProcessData();
                }
            }
                break;
        case 3:
            //IMU data

            frame[data_pos++]=tmp;
            if(data_pos>12)
            {
                usart_state = 0;
                ProcessData();
            }
            break;
        default:
                break;
        }
    }
}

void RTLSClient::tcpnewData()
{
    QByteArray data = m_Socket->readAll();
    qDebug()<<"In tcpnewData()";
    qDebug()<<data;
    raw_data_process(data);
}

void RTLSClient::newData()
{
    QByteArray data = _serial->readAll();
    raw_data_process(data);
}


//calculate average (of last 50) excluding min and max
double RTLSClient::process_avg(int idx)
{
    double max, min, sum;
    int i;

    sum = max = min = _ancRangeArray[idx][0];

    for(i=0; i<ANC_RANGE_HIST; i++)
    {
        if (_ancRangeArray[idx][i] > max) max = _ancRangeArray[idx][i];
        if (_ancRangeArray[idx][i] < min) min = _ancRangeArray[idx][i];
        sum += _ancRangeArray[idx][i];
    }

    sum = sum - max - min;

    return sum / (ANC_RANGE_HIST - 2);
}

void RTLSClient::processAnchRangeReport(int aid, int tid, int range, int lnum, int seq)
{
    QDateTime now = QDateTime::currentDateTime();
    QString nowstr = now.toString("T:hhmmsszzz:");
    //qDebug() << "a and t " << aid << tid << "correction = " << (_ancArray[aid].tagRangeCorection[tid] * 0.01);

    //log data to file
    if(_file)
    {
        //QString s =  nowstr + QString("RA:%1:%2:%3:%4:%5:%6\n").arg(tid).arg(aid).arg(range).arg(0).arg(seq).arg(lnum);
        //QTextStream ts( _file );
       // ts << s;
    }

    //find the anchor in the list (A0 to A1, is the same as A1 to A0)
    _ancRangeValues[aid][tid] = ((double)range) / 1000;
    _ancRangeValues[tid][aid] = _ancRangeValues[aid][tid];

    if(seq != _ancRangeLastSeq) //new ranges - send signal to GUI
    {
        //first we store the 50 ranges and find and average range, then we calculate position
        if(_ancRangeCount < ANC_RANGE_HIST)
        {
            _ancRangeArray[0][_ancRangeCount] = _ancRangeValues[0][1]; //range A0-A1
            _ancRangeArray[1][_ancRangeCount] = _ancRangeValues[0][2]; //range A0-A2
            _ancRangeArray[2][_ancRangeCount] = _ancRangeValues[1][2]; //rnage A1-A2
            _ancRangeCount++;
        }
        else //calculate average and then location
        {
            _ancRangeCount = 0;

            if(_useAutoPos) //if Anchor auto positioning is enabled then process Anchor-Anchor TWR data
            {
                //we have 3 ranges (A0 to A1, A0 to A2 and A1 to A2)
                //calculate A0, A1 and A2 coordinates (x, y) based on A0 = 0,0 and assume A2 is to the right of A1

                int nNodes = 3;
                int viewNode = 0;
                mat twrdistance = zeros<mat>(nNodes,nNodes);
                mat transCoord = zeros<mat>(nNodes,nDim);
                mat estCoord = zeros<mat>(nNodes,nDim);

                //calculate average (exclude min, max)
                _ancRangeValuesAvg[0][1] = _ancRangeValuesAvg[1][0] = process_avg(0);
                _ancRangeValuesAvg[0][2] = _ancRangeValuesAvg[2][0] = process_avg(1);
                _ancRangeValuesAvg[1][2] = _ancRangeValuesAvg[2][1] = process_avg(2);

                for (int i = 0; i<nNodes; i++)                  // change the array to mat format
                {
                    for (int j = 0; j<nNodes; j++)
                    {
                        twrdistance(i,j) =  _ancRangeValuesAvg[i][j];
                    }
                }

                mds(twrdistance, nNodes, viewNode, &transCoord); // Using multi-dimension scaling to estimation the shape

                angleRotation(transCoord, nNodes, &estCoord); // estCoord is the coordinates with a1 on the x axis and a2 in the first quadrant

                //emit ancRanges(_ancRangeValues[0][1], _ancRangeValues[0][2], _ancRangeValues[1][2]); //send the update to graphic
                for(int i=0; i<(MAX_NUM_ANCS-1); i++) // Only update positions of A0, A1 and A2
                {
                    _ancArray[i].x = estCoord.at(i,0);
                    _ancArray[i].y = estCoord.at(i,1);

                    emit anchPos(i, _ancArray[i].x, _ancArray[i].y, _ancArray[i].z, false, true); // Update table entry
                }
            }
        }
    }

    _ancRangeLastSeq = seq;
}





void RTLSClient::mds(mat twrdistance, int nNodes, int viewNode, mat* transCoord)
{
    mat         distSquared = zeros<mat>(nNodes,nNodes);
    mat         u = zeros<mat>(nNodes,nNodes);
    mat         v = zeros<mat>(nNodes,nNodes);
    colvec      s = zeros<vec>(nNodes);
    mat         estGeom = zeros<mat>(nNodes,nDim);

    distSquared = square(twrdistance);

    mat centeringOperator = eye<mat>(nNodes,nNodes)-(ones<mat>(nNodes,nNodes)/nNodes);

    mat centeredDistSquared = -0.5 * centeringOperator * distSquared * centeringOperator;

    svd(u,s,v,centeredDistSquared);

    for (int i = 0; i<nDim; i++)
    {
        estGeom.col(i) = u.col(i)*sqrt(s(i));
    }

    for (int i = 0; i<nNodes; i++)
    {
        transCoord->row(i) = estGeom.row(i)-estGeom.row(viewNode);
    }


}

void RTLSClient::angleRotation(mat transCoord, int nNodes, mat* estCoord)
{
    mat rotationMatrix = -ones<mat>(2,2);
    colvec transdistance = zeros(nNodes,1);
    mat Coord = zeros<mat>(nNodes,nDim);


    for (int i = 0; i<nNodes; i++)
    {
        transdistance.at(i) = sqrt(transCoord(i,0)*transCoord(i,0) + transCoord(i,1)*transCoord(i,1));

    }


    colvec currentAngle = acos(transCoord.col(0)/transdistance);

    for (int i = 0; i<nNodes; i++)
    {
        if (transCoord(i,1)<0)
        {
            currentAngle(i) = -currentAngle(i);
        }
    }

    double rotateAngle = currentAngle(1);

    rotationMatrix << cos(rotateAngle) << (-sin(rotateAngle)) << endr
                   << sin(rotateAngle) << cos(rotateAngle) <<endr;

    Coord = transCoord*rotationMatrix;

    if (Coord.at(2,1)<0)
    {
        Coord.at(2,1) = -Coord.at(2,1);
    }

    *estCoord = Coord;

}



void RTLSClient::processTagRangeReport(int aid, int tid, int range, int lnum, int seq)
{
    int range_corrected = range + (_ancArray[aid].tagRangeCorection[tid] * 10); //range correction is in cm (range is in mm)
    int idx = ensureTagIndex(tid);

    QDateTime now = QDateTime::currentDateTime();
    QString nowstr = now.toString("T:hhmmsszzz:");
    //qDebug() << "a and t " << aid << tid << "correction = " << (_ancArray[aid].tagRangeCorection[tid] * 0.01);

    //log data to file
    if(_file)
    {
        //QString s =  nowstr + QString("RR:%1:%2:%3:%4:%5:%6\n").arg(tid).arg(aid).arg(range).arg(range_corrected).arg(seq).arg(lnum);
        //QTextStream ts( _file );
        //ts << s;
    }

    tag_reports_t rp = _tagList.at(idx);
    rp.latestRange[aid & 0x3] = range_corrected;

    emit tagRange(tid, aid, (range_corrected * 0.001)); //convert to meters

    if(rp.rangeSeq == seq) // we have already received range from one or more anchors with this seq
    {
        rp.rangeCount[seq & 0xFF]++;
        rp.rangeSeq = seq & 0xFF;
        rp.rangeValue[seq][aid & 0x3] = range_corrected;
    }
    else //this is the 1st range from this range sequence
    {
        rp.rangeCount[seq & 0xFF] = 1;
        rp.rangeSeq = seq & 0xFF;
        rp.rangeValue[seq][aid & 0x3] = range_corrected;
    }

    //update the list entry
    _tagList.replace(idx, rp);
}
void RTLSClient::trilaterateTag(int tid, int seq)
{
    static uint8_t lastvalue;
    uint16_t i;
    int idx = ensureTagIndex(tid), count = 0;
    //bool trilaterate = false;
    vec3d report;
    bool newposition = false;
    int nolocation = 0;
    int lastSeq = 0;
    QDateTime now = QDateTime::currentDateTime();
    QString nowstr = now.toString("T:hhmmsszzz:");


    tag_reports_t rp = _tagList.at(idx);

    if(lastvalue>seq)
    {
        for (i=0; i<256; i++)
            rp.rangeCount[i]  =0;
    }
    lastvalue = seq;

    lastSeq = (seq-1) & 0xFF ;
    count = rp.rangeCount[lastSeq] ;


    //qDebug() << "try to get location" ;
    if(rp.latestRange[3] != 0)
    {
        count=4;
    }
    else
    {
        count=3;
    }
    if(!rp.imuMoved)//not moved
    {
        if(calculateTagLocation(&report, count, rp.latestRange) >= 0)
        {
            newposition = true;
            rp.numberOfLEs++;
            //log data to file
            if(_file)
            {
                QString s = nowstr + QString("Location:TAGID = %1, Seq = %2 :[x = %3,y = %4,z = %5]:").arg(tid).arg(lastSeq).arg(report.x).arg(report.y).arg(report.z) ;
                QTextStream ts( _file );
                ts << s;
            }

            //qDebug() << "emit tagPos" << rp.numberOfLEs;

            if(_usingFilter == 0)
            {
                emit tagPos(tid, report.x, report.y, report.z); //send the update to graphic
                rp.last_x = report.x;
                rp.last_y = report.y;
                rp.last_z = report.z;
            }
            if(nolocation)
            {
                emit statusBarMessage("");
            }

            nolocation = 0;

        }
        else //no solution
        {
            nolocation++;

            //log data to file
            if(_file)
            {
               QString s = nowstr + "Warning : location No Solution";
               QTextStream ts( _file );
               ts << s;
            }

            if( nolocation >= 5)
            {
                emit statusBarMessage("No location solution.");
            }
        }
    }else{

        qDebug() << "IMU First";
        newposition = true;
        rp.numberOfLEs++;
        report.x = rp.last_x;
        report.y = rp.last_y;
        report.z = rp.last_z;
    }

    rp.rangeCount[lastSeq] = 0;
    rp.imuMoved = false;

    //update the list entry
    _tagList.replace(idx, rp);

    //update statistics if new position has been calculated
    if(newposition)
    {
        updateTagStatistics(idx, report.x, report.y, report.z);

        if(_usingFilter != 0)
        {
            emit tagPos(tid, rp.fx, rp.fy, rp.fz); //send the update to graphic
        }
    }
}

int RTLSClient::calculateTagLocation(vec3d *report, int count, int *ranges)
{
    int result = 0;
    vec3d anchorArray[4];

    anchorArray[0].x = _ancArray[0].x;
    anchorArray[0].y = _ancArray[0].y;
    anchorArray[0].z = _ancArray[0].z;

    anchorArray[1].x = _ancArray[1].x;
    anchorArray[1].y = _ancArray[1].y;
    anchorArray[1].z = _ancArray[1].z;

    anchorArray[2].x = _ancArray[2].x;
    anchorArray[2].y = _ancArray[2].y;
    anchorArray[2].z = _ancArray[2].z;

    anchorArray[3].x = _ancArray[3].x;
    anchorArray[3].y = _ancArray[3].y;
    anchorArray[3].z = _ancArray[3].z;

    result = GetLocation(report, ((count==4) ? 1 : 0), &anchorArray[0], ranges);

    return result;
}

void RTLSClient::setGWReady(bool set)
{
    _graphicsWidgetReady = set;
}

void r95Sort (double s[], int l, int r)
{
    int i,j;
    double x;
    if(l<r)
    {
        i = l;
        j = r;
        x = s[i];
        while(i<j)
        {
            while (i<j&&s[j]>x) j--;
            if (i<j) s[i++] = s[j];
            while (i<j&&s[i]<x) i++;
            if (i < j) s[j--] = s[i];
        }
        s[i] = x;
        r95Sort(s, l, i-1);
        r95Sort(s, i+1, r);
    }

}

void RTLSClient::connectionStateChanged(SerialConnection::ConnectionState state)
{
    qDebug() << "RTLSClient::connectionStateChanged " << state;

    if(state == SerialConnection::Disconnected) //disconnect from Serial Port
    {
        if(_serial != NULL)
        {
            disconnect(_serial, SIGNAL(readyRead()), this, SLOT(newData()));
            _serial = NULL;
        }
        if(_file)
        {
            _file->close(); //close the Log file
        }
    }

}

void RTLSClient::addMissingAnchors(void)
{
    int i;

    //check how many anchors were added and add placeholders for any missing ones
    for(i=0; i<MAX_NUM_ANCS; i++)
    {
        if(_ancArray[i].id == 0xff)
        {
            _ancArray[i].id = i;
            emit anchPos(i, _ancArray[i].x, _ancArray[i].y, _ancArray[i].z, false, false);
        }
    }

    emit centerOnAnchors();
}

void RTLSClient::loadConfigFile(QString filename)
{
    QFile file(filename);
    QDomDocument doc;
    double x[4] = {0.0, 5.0, 0.0, 5.0};
    double y[4] = {0.0, 0.0, 5.0, 5.0};

    for(int i=0; i<MAX_NUM_ANCS; i++)
    {
        _ancArray[i].id = 0xff;
        _ancArray[i].label = "";
        _ancArray[i].x = x[i];
        _ancArray[i].y = y[i];
        _ancArray[i].z = 3.00;

        for(int j = 0; j<MAX_NUM_TAGS; j++)
        {
            _ancArray[i].tagRangeCorection[j] =  0;
        }
    }

    if(file.open(QFile::ReadOnly | QFile::Text) && doc.setContent(&file, false))
    {
        const QDomElement root = doc.documentElement();
        if(root.tagName() == "config")
        {
            QDomNode node = root.firstChild();
            while(!node.isNull())
            {
                const QDomElement anc = node.toElement();
                if(!anc.isNull() && anc.tagName() == "anc")
                {
                    const int id = anc.attribute("ID", "-1").toInt();
                    if(id >= 0 && id < MAX_NUM_ANCS)
                    {
                        _ancArray[id].id = static_cast<uint64_t>(id);
                        _ancArray[id].label = anc.attribute("label", "");
                        _ancArray[id].x = anc.attribute("x", QString::number(_ancArray[id].x)).toDouble();
                        _ancArray[id].y = anc.attribute("y", QString::number(_ancArray[id].y)).toDouble();
                        _ancArray[id].z = anc.attribute("z", QString::number(_ancArray[id].z)).toDouble();

                        for(int j = 0; j < MAX_NUM_TAGS; ++j)
                        {
                            const QString key = QString("t%1").arg(j);
                            _ancArray[id].tagRangeCorection[j] = anc.attribute(key, "0").toInt();
                        }
                    }
                }
                node = node.nextSibling();
            }
        }
        file.close();
    }

    for(int i = 0; i < MAX_NUM_ANCS; i++)
    {
        if(i <= 2)
        {
            emit anchPos(i, _ancArray[i].x, _ancArray[i].y, _ancArray[i].z, true, false);
        }
        else if(i == 3)
        {
            emit anchPos(i, _ancArray[i].x, _ancArray[i].y, _ancArray[i].z, false, false);
        }
    }

    addMissingAnchors();
}

QDomElement AnchorToNode( QDomDocument &d, anc_struct_t * anc )
{
    QDomElement cn = d.createElement( "anc" );
    cn.setAttribute("ID", QString::number(anc->id));
    cn.setAttribute("label", anc->label);
    cn.setAttribute("x", anc->x);
    cn.setAttribute("y", anc->y);
    cn.setAttribute("z", anc->z);
    cn.setAttribute("t0", anc->tagRangeCorection[0]);
    cn.setAttribute("t1", anc->tagRangeCorection[1]);
    cn.setAttribute("t2", anc->tagRangeCorection[2]);
    cn.setAttribute("t3", anc->tagRangeCorection[3]);
    cn.setAttribute("t4", anc->tagRangeCorection[4]);
    cn.setAttribute("t5", anc->tagRangeCorection[5]);
    cn.setAttribute("t6", anc->tagRangeCorection[6]);
    cn.setAttribute("t7", anc->tagRangeCorection[7]);

    return cn;
}

void RTLSClient::saveConfigFile(QString filename)
{
    QFile file( filename );
    int i = 0;

    if (!file.open(QFile::WriteOnly | QFile::Text))
    {
        qDebug(qPrintable(QString("Error: Cannot read file %1 %2").arg(filename).arg(file.errorString())));
        return;
    }

    QDomDocument doc;

    // Adding tag config root
    QDomElement config = doc.createElement("config");
    doc.appendChild(config);

    while (i < MAX_NUM_ANCS)
    {
        config.appendChild( AnchorToNode(doc, &_ancArray[i]) );
        i++;
    }

    QTextStream ts( &file );
    ts << doc.toString();

    file.close();

    if(_file)
    {
        _file->flush();
    }

    qDebug() << doc.toString();
}


void RTLSClient::updateAnchorXYZ(int id, int x, double value)
{
    QDateTime now = QDateTime::currentDateTime();
    QString nowstr = now.toString("T:hhmmsszzz:");
    if(x == 1)
    {
        _ancArray[id].x = value;
    }
    else if (x == 2)
    {
        _ancArray[id].y = value;
    }
    else if (x == 3)
    {
        _ancArray[id].z = value;
    }

    if(_file)
    {
        //QString s =  nowstr + QString("AP:%1:%2:%3:%4\n").arg(id).arg(_ancArray[id].x).arg(_ancArray[id].y).arg(_ancArray[id].z);
        //QTextStream ts( _file );
        //ts << s;
    }
}


void RTLSClient::updateTagCorrection(int aid, int tid, int value)
{
    tid &= 0x7;
    _ancArray[aid].tagRangeCorection[tid] = value;
}

int* RTLSClient::getTagCorrections(int anchID)
{
    return &_ancArray[anchID].tagRangeCorection[0];
}
