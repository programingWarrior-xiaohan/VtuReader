#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <map>
#include <limits>
#include <utility>
#include <cstring>
#include <cctype>
#include <cstdlib>
#include <chrono>
#include <thread>
#include <mutex>
#include <functional>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>
#include <vtkDataSet.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkDoubleArray.h>
#include <vtkPointData.h>
#include <vtkCellData.h>
#include <vtkDataSetMapper.h>
#include <vtkActor.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkProperty.h>
#include <vtkIdList.h>
#include <vtkCellTypes.h>
#include <vtkScalarBarActor.h>
#include <vtkLookupTable.h>
#include <vtkColorTransferFunction.h>
#include <vtkTextProperty.h>
#include <vtkCommand.h>
#include <vtkTextActor.h>
#include <vtkIdTypeArray.h>
#include <vtkUnsignedCharArray.h>
#include <future>


#include <QByteArray>
#include<QtXml/qxml.h>
#include<qdebug.h>
#include<QString>
#include<QXmlStreamReader>
using namespace std;

// =================================================================================
// =================== 高性能重构: OptimizedVtuReader 类 ======================
// =================================================================================
// 策略: 将整个文件一次性读入内存缓冲区，然后使用指针进行极速解析。
// 这将 I/O 开销降至最低，并利用了 C-style 函数 (strtod, strtoll, strstr) 的高性能。

class OptimizedVtuReader {		
public:
	bool readVtuFile(const QString& filePath, vtkSmartPointer<vtkUnstructuredGrid> grid);

private:
	

	//辅助函数
	QString getShortFileName(const QString& filePath);
	bool loadFile(const QString& filePath);                                               //加载文件到内存
	bool parseDataArray(QXmlStreamReader& xml, int expectedSize, const QString& dataType, vtkSmartPointer<vtkUnstructuredGrid> grid);
	bool parseCellsFromText(const QString& connText,
		const QString& offsetsText,
		const QString& typesText,
		int numCells,
		vtkSmartPointer<vtkUnstructuredGrid> grid);
	void skipWhitespace(const char*& p);
	void skipLine(const char*& p);
	bool OptimizedVtuReader::getLastNumber(const char* cursor2, long long* num);

	//解析vtu文件(流式解析)
	bool parseUnstructuredGrid(QXmlStreamReader& xml, vtkSmartPointer<vtkUnstructuredGrid> grid);
	bool parsePiece(QXmlStreamReader& xml, vtkSmartPointer<vtkUnstructuredGrid> grid);
	bool parsePieceData(QXmlStreamReader& xml, int numberOfPoints, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid);

	bool parsePoints(QXmlStreamReader& xml, int numberOfPoints, vtkSmartPointer<vtkUnstructuredGrid> grid);
	bool parseCells(QXmlStreamReader& xml, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid);
	bool parsePointData(QXmlStreamReader& xml, int numberOfPoints, vtkSmartPointer<vtkUnstructuredGrid> grid);
	bool parseCellData(QXmlStreamReader& xml, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid);
	


private:
	QByteArray fileData;
};

// --- 实现 ---

// 主入口函数: 将整个文件读入内存
bool OptimizedVtuReader::readVtuFile(const QString& filePath, vtkSmartPointer<vtkUnstructuredGrid> grid)
{
	if (loadFile(filePath)!=true)
	{
		//qWarning() << "没有可用的文件数据";
		return false;
	}
	QXmlStreamReader reader(fileData);
	return parseUnstructuredGrid(reader, grid);
}
bool OptimizedVtuReader::parseUnstructuredGrid(QXmlStreamReader& xml, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();

		if (token == QXmlStreamReader::StartElement && xml.name() == "UnstructuredGrid") {
			return parsePiece(xml, grid);
		}
	}
	return false;
}
bool OptimizedVtuReader::parsePiece(QXmlStreamReader& xml, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();

		if (token == QXmlStreamReader::StartElement && xml.name() == "Piece") {
			QXmlStreamAttributes attrs = xml.attributes();
			int numberOfPoints = attrs.value("NumberOfPoints").toString().toInt();
			int numberOfCells = attrs.value("NumberOfCells").toString().toInt();

			qDebug() << "网格信息: 点数 =" << numberOfPoints << "单元数 =" << numberOfCells;

			// 解析各个数据部分
			return parsePieceData(xml, numberOfPoints, numberOfCells, grid);
		}
	}
	return false;
}
// 解析 Piece 内的各种数据
bool OptimizedVtuReader::parsePieceData(QXmlStreamReader& xml, int numberOfPoints, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();

		if (token == QXmlStreamReader::StartElement) {
			QString elementName = xml.name().toString();

			if (elementName == "Points") {
				if (!parsePoints(xml, numberOfPoints,grid)) {
					return false;
				}
			}
			else if (elementName == "Cells") {
				if (!parseCells(xml, numberOfCells, grid)) {
					return false;
				}
			}
			else if (elementName == "PointData") {
				if (!parsePointData(xml, numberOfPoints, grid)) {
					return false;
				}
			}
			else if (elementName == "CellData") {
				if (!parseCellData(xml, numberOfCells, grid)) {
					return false;
				}
			}
		}
		else if (token == QXmlStreamReader::EndElement && xml.name() == "Piece") {
			return true; // Piece 解析完成
		}
	}
	return false;
}
bool OptimizedVtuReader::parsePoints(QXmlStreamReader& xml, int numberOfPoints, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	qDebug() << "开始解析点坐标数据...";
	
	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();
		QXmlStreamAttributes attrs = xml.attributes();
		if (token == QXmlStreamReader::StartElement && xml.name() == "DataArray" && attrs.value("Name") == "Points") {
			xml.readNext();
			QString pointsText = xml.text().toString();
			//const char* cursor = pointsText.toUtf8().constData();               //将QString转换为char*字符串
			QByteArray utf8Data = pointsText.toUtf8();  // 延长生命周期
			const char* cursor = utf8Data.constData();
			auto points = vtkSmartPointer<vtkPoints>::New();
			points->SetDataTypeToDouble();
			points->SetNumberOfPoints(numberOfPoints);
			double* dataPtr = static_cast<double*>(points->GetVoidPointer(0));
			char* end;

			for (int i = 0; i < numberOfPoints; ++i) {
				skipWhitespace(cursor);
				if (*cursor == '\0') { cerr << "Error: Buffer ended unexpectedly while reading points." << endl; return false; }

				dataPtr[0] = strtod(cursor, &end); if (cursor == end) return false; cursor = end;
				dataPtr[1] = strtod(cursor, &end); if (cursor == end) return false; cursor = end;
				dataPtr[2] = strtod(cursor, &end); if (cursor == end) return false; cursor = end;
				dataPtr += 3;
			}
			grid->SetPoints(points);
			cout << xml.atEnd() << xml.hasError() << endl;

		}
		else if (token == QXmlStreamReader::EndElement && xml.name() == "Points") {
			return true;
		}
	}

	return false;
}
// 解析单元数据
bool OptimizedVtuReader::parseCells(QXmlStreamReader& xml, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	qDebug() << "开始解析单元数据...";

	// 这里需要解析 connectivity, offsets, types 三个数组
	// 简化实现，实际需要完整解析

	QString connectivityText, offsetsText, typesText;
	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();

		if (token == QXmlStreamReader::StartElement && xml.name() == "DataArray") {
			QXmlStreamAttributes attrs = xml.attributes();
			QString name = attrs.value("Name").toString();

			if (name == "connectivity") {
				connectivityText = xml.readElementText();
			}
			else if (name == "offsets") {
				offsetsText = xml.readElementText();
			}
			else if (name == "types")
				typesText = xml.readElementText();
			if(!connectivityText.isEmpty()&&!offsetsText.isEmpty()&&!typesText.isEmpty())
				parseCellsFromText(connectivityText, offsetsText, typesText, numberOfCells, grid);
		}
		else if (token == QXmlStreamReader::EndElement && xml.name() == "Cells") {
			return true;
		}
	}
	return false;
}
// 解析点数据（物理场数据）
bool OptimizedVtuReader::parsePointData(QXmlStreamReader& xml, int numberOfPoints, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	QXmlStreamAttributes pointDataAttrs = xml.attributes();
	QString scalars = pointDataAttrs.value("Scalars").toString();
	QString vectors = pointDataAttrs.value("Vectors").toString();

	qDebug() << "开始解析点数据: Scalars=" << scalars << "Vectors=" << vectors;

	int dataArrayCount = 0;

	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();

		if (token == QXmlStreamReader::StartElement && xml.name() == "DataArray") {
			dataArrayCount++;
			if (!parseDataArray(xml, numberOfPoints, "PointData",grid)) {
				return false;
			}
		}
		else if (token == QXmlStreamReader::EndElement && xml.name() == "PointData") {
			return true;
		}
	}

	//qDebug() << "点数据解析完成，找到" << dataArrayCount << "个数据数组";
	return false;
}

// 解析单元数据
bool OptimizedVtuReader::parseCellData(QXmlStreamReader& xml, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	qDebug() << "开始解析单元数据...";

	int dataArrayCount = 0;

	while (!xml.atEnd() && !xml.hasError()) {
		QXmlStreamReader::TokenType token = xml.readNext();

		if (token == QXmlStreamReader::StartElement && xml.name() == "DataArray") {
			dataArrayCount++;
			if (!parseDataArray(xml, numberOfCells, "CellData",grid)) {
				return false;
			}
		}
		else if (token == QXmlStreamReader::EndElement && xml.name() == "CellData") {
			return true;
		}
	}

	//qDebug() << "单元数据解析完成，找到" << dataArrayCount << "个数据数组";
	return false;
}


//------------------辅助函数--------------------------
//将xml一次性读取内存 存储为二进制数据
bool OptimizedVtuReader::loadFile(const QString& filePath)
{
	QFile file(filePath);
	if (!file.open(QIODevice::ReadOnly)) {
		qWarning() << "无法打开文件:" << filePath;
		return false;
	}

	fileData = file.readAll();
	file.close();

	if (fileData.isEmpty()) {
		qWarning() << "文件为空:" << filePath;
		return false;
	}

	qDebug() << getShortFileName(filePath) + " has been read successly size is:" << fileData.size() << "byte";
	return true;
}
//从字符串中解析单元
bool OptimizedVtuReader::parseCellsFromText(const QString& connText,
	const QString& offsetsText,
	const QString& typesText,
	int numCells,
	vtkSmartPointer<vtkUnstructuredGrid> grid) {
	//QStringList list = connText.split(QRegExp("\\s+"), QString::SkipEmptyParts);
	long long connectivityNums;
	char* end;
	/*const char* cursor1 = connText.toUtf8().constData();
	const char* cursor2 = offsetsText.toUtf8().constData();
	const char* cursor3 = typesText.toUtf8().constData();*/
	QByteArray utf8Data1 = connText.toUtf8();  // 延长生命周期
	const char* cursor1 = utf8Data1.constData();
	QByteArray utf8Data2 = offsetsText.toUtf8();  // 延长生命周期
	const char* cursor2 = utf8Data2.constData();
	QByteArray utf8Data3 = typesText.toUtf8();  // 延长生命周期
	const char* cursor3 = utf8Data3.constData();

	long long prev_cursor2 = 0;                          //上一个cursor2所指向的值
	long long curr_cursor2 = 0;                          //当前cursor2所指向的值
	//0.求出连接数
	if (!getLastNumber(cursor2, &connectivityNums))      //求出offsets串中最后一个数字（连接数）
	{
		qWarning() << "Parse offsets parts error";
		return false;
	}
	connectivityNums += numCells;                        //每一个单元额外包含一个数值表示大小
	auto connectivity = vtkSmartPointer<vtkIdTypeArray>::New();
	connectivity->SetNumberOfValues(connectivityNums);
	vtkIdType* connPtr = connectivity->GetPointer(0);

	// 1. 读取单元连接性
	for (int i = 0; i < numCells; ++i) {
		//skipWhitespace(cursor2);

		if (*cursor2 == '\0') { cerr << "Error reading cell connectivity for cell " << i << endl; return false; }
		curr_cursor2 = strtoll(cursor2, &end, 10);
		long long num_points_in_cell = curr_cursor2 - prev_cursor2;
		prev_cursor2 = curr_cursor2;
		if (cursor2 == end) return false; cursor2 = end;
		*connPtr++ = static_cast<vtkIdType>(num_points_in_cell);

		//skipWhitespace(cursor1);
		for (int j = 0; j < num_points_in_cell; ++j) {
			long long point_id = strtoll(cursor1, &end, 10);
			if (cursor1 == end) return false; cursor1 = end;
			*connPtr++ = static_cast<vtkIdType>(point_id);
		}
	}
	std::vector<int> cell_types;
	cell_types.reserve(numCells);
	for (int i = 0; i < numCells; ++i) {
		//skipWhitespace(cursor3);
		if (*cursor3 == '\0') { cerr << "Error reading cell type for cell " << i << endl; return false; }
		long long type = strtoll(cursor3, &end, 10);
		if (cursor3 == end) return false; cursor3 = end;
		cell_types.push_back(static_cast<int>(type));
	}

	auto cellArray = vtkSmartPointer<vtkCellArray>::New();
	cellArray->SetCells(numCells, connectivity);
	grid->SetCells(cell_types.data(), cellArray);

	return true;
}
// 解析单个 DataArray
bool OptimizedVtuReader::parseDataArray(QXmlStreamReader& xml, int expectedSize, const QString& dataType, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	QXmlStreamAttributes attrs = xml.attributes();

	QString name = attrs.value("Name").toString();
	QString type = attrs.value("type").toString();
	QString format = attrs.value("format").toString();
	int numberOfComponents = attrs.value("NumberOfComponents").toString().toInt();
	numberOfComponents = numberOfComponents == 0 ? 1 : numberOfComponents;
	QString rangeMin = attrs.value("RangeMin").toString();
	QString rangeMax = attrs.value("RangeMax").toString();

	qDebug() << "解析" << dataType << "数据数组:" << name
		<< "类型:" << type << "格式:" << format
		<< "组件数:" << numberOfComponents
		<< "范围: [" << rangeMin << ", " << rangeMax << "]";

	xml.readNext();
	QString dataText = xml.text().toString();
	//const char * cursor = dataText.toUtf8().constData();
	QByteArray utf8Data = dataText.toUtf8();  // 延长生命周期
	const char* cursor = utf8Data.constData();

	// 创建 VTK 数据数组
	vtkSmartPointer<vtkDoubleArray> dataArray = vtkSmartPointer<vtkDoubleArray>::New();
	dataArray->SetName(name.toUtf8().constData());
	dataArray->SetNumberOfComponents(numberOfComponents);
	dataArray->SetNumberOfTuples(expectedSize);
	double* dataPtr = dataArray->GetPointer(0);
	char* end;
	for (int i = 0; i < expectedSize*numberOfComponents; ++i) {
		//skipWhitespace(cursor);
		if (*cursor == '\0') return false;
		dataPtr[i] = strtod(cursor, &end);
		if (cursor == end) return false; cursor = end;
	}
	

	// 将数据数组添加到网格
	if (dataType == "PointData") {
		grid->GetPointData()->AddArray(dataArray);
	}
	else if (dataType == "CellData") {
		grid->GetCellData()->AddArray(dataArray);
	}


	return true;
}
//获取最后一个数字
bool OptimizedVtuReader::getLastNumber(const char* cursor2, long long* num) {
	// 获取字符串长度
	int len = strlen(cursor2);
	if (len == 0) {
		return false; // 空字符串处理
	}

	int i = len - 1;

	// 反向跳过末尾的所有空白字符（包括空格、制表符等）
	while (i >= 0 && isspace((unsigned char)cursor2[i])) {
		i--;
	}

	if (i < 0) {
		return false; // 字符串仅包含空白字符
	}

	// 继续反向遍历，找到最后一个数字序列的起始位置（遇到空白或字符串开头停止）
	while (i >= 0 && !isspace((unsigned char)cursor2[i])) {
		i--;
	}
	int startIndex = i + 1; // 数字序列的起始位置
	*num = atoll(cursor2 + startIndex);
	return true;
}
//获取短文件名
QString OptimizedVtuReader::getShortFileName(const QString& filePath) {
	size_t last_slash_pos = filePath.lastIndexOf("/");
	if (last_slash_pos != -1) { return filePath.right(filePath.length() - last_slash_pos - 1); }
	return filePath;
}
void OptimizedVtuReader::skipWhitespace(const char*& p) {
	while (*p != '\0' && isspace(static_cast<unsigned char>(*p))) {
		p++;
	}
}
void OptimizedVtuReader::skipLine(const char*& p) {
	while (*p != '\n' && *p != '\0') {
		p++;
	}
	if (*p == '\n') {
		p++;
	}
}
//int main()
//{
//	OptimizedVtuReader reader;
//	vtkSmartPointer<vtkUnstructuredGrid> grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
//	reader.readVtuFile("E:/SAM-file/vtuout000304.vtu",grid);
//	cout << "-----------------verify-----------------------" << endl;
//	int number = grid->GetNumberOfPoints();
//	vtkSmartPointer<vtkPoints> points = grid->GetPoints();
//	std::cout << "There are" << number << "nodes" << "Print the first 5 nodes below";
//	for (int i = 0; i < 5; i++)
//	{
//		auto point = points->GetPoint(i);
//		cout << "[" << i << "]" << point[0] << " " << point[1] << " " << point[2] << endl;
//	}
//	int number = grid->GetNumberOfCells();
//	vtkSmartPointer<vtkCell> points = grid->GetCells();
//	std::cout << "There are" << number << "cells" << "Print the first 5 cells below";
//
//}
#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>
#include <vtkPoints.h>
#include <vtkCell.h>
#include <vtkCellData.h>
#include <vtkPointData.h>
#include <vtkDataSetAttributes.h>
#include <iostream>

void printPointData(vtkUnstructuredGrid* grid) {
	vtkPointData* pointData = grid->GetPointData();
	int numArrays = pointData->GetNumberOfArrays();

	std::cout << "\n=== Point Data (first 5 points) ===" << std::endl;
	std::cout << "Number of point data arrays: " << numArrays << std::endl;

	for (int i = 0; i < numArrays; i++) {
		vtkDataArray* array = pointData->GetArray(i);
		std::cout << "\nArray " << i << ": " << array->GetName()
			<< " (components: " << array->GetNumberOfComponents() << ")" << std::endl;

		for (int j = 0; j < 5 && j < array->GetNumberOfTuples(); j++) {
			std::cout << "Point[" << j << "]: ";
			for (int k = 0; k < array->GetNumberOfComponents(); k++) {
				std::cout << array->GetComponent(j, k) << " ";
			}
			std::cout << std::endl;
		}
	}
}

void printCellData(vtkUnstructuredGrid* grid) {
	vtkCellData* cellData = grid->GetCellData();
	int numArrays = cellData->GetNumberOfArrays();

	std::cout << "\n=== Cell Data (first 5 cells) ===" << std::endl;
	std::cout << "Number of cell data arrays: " << numArrays << std::endl;

	for (int i = 0; i < numArrays; i++) {
		vtkDataArray* array = cellData->GetArray(i);
		std::cout << "\nArray " << i << ": " << array->GetName()
			<< " (components: " << array->GetNumberOfComponents() << ")" << std::endl;

		for (int j = 0; j < 5 && j < array->GetNumberOfTuples(); j++) {
			std::cout << "Cell[" << j << "]: ";
			for (int k = 0; k < array->GetNumberOfComponents(); k++) {
				std::cout << array->GetComponent(j, k) << " ";
			}
			std::cout << std::endl;
		}
	}
}

void verifyVtuFile(const QString& filename) {
	OptimizedVtuReader reader;
	vtkSmartPointer<vtkUnstructuredGrid> grid = vtkSmartPointer<vtkUnstructuredGrid>::New();

	std::cout << "Reading file: " << filename.toStdString() << std::endl;
	reader.readVtuFile(filename, grid);

	std::cout << "\n----------------- Verification Start -----------------------" << std::endl;

	// 1. Verify point coordinates
	int numPoints = grid->GetNumberOfPoints();
	vtkSmartPointer<vtkPoints> points = grid->GetPoints();

	std::cout << "\n=== Point Coordinates ===" << std::endl;
	std::cout << "Total points: " << numPoints << std::endl;
	std::cout << "First 5 point coordinates:" << std::endl;

	for (int i = 0; i < 5 && i < numPoints; i++) {
		double point[3];
		points->GetPoint(i, point);
		std::cout << "Point[" << i << "]: "
			<< point[0] << ", " << point[1] << ", " << point[2] << std::endl;
	}

	// 2. Verify cell connectivity
	int numCells = grid->GetNumberOfCells();

	std::cout << "\n=== Cell Connectivity ===" << std::endl;
	std::cout << "Total cells: " << numCells << std::endl;
	std::cout << "First 5 cell types and point IDs:" << std::endl;

	for (int i = 0; i < 5 && i < numCells; i++) {
		vtkCell* cell = grid->GetCell(i);
		std::cout << "Cell[" << i << "]: ";
		std::cout << "Type: " << cell->GetClassName()
			<< " (VTK type ID: " << cell->GetCellType() << "), ";
		std::cout << "Point IDs: ";

		for (int j = 0; j < cell->GetNumberOfPoints(); j++) {
			std::cout << cell->GetPointId(j);
			if (j < cell->GetNumberOfPoints() - 1) {
				std::cout << ", ";
			}
		}
		std::cout << std::endl;
	}

	// 3. Verify point data
	printPointData(grid);

	// 4. Verify cell data
	printCellData(grid);

	std::cout << "\n----------------- Verification Complete -----------------------" << std::endl;
}

int main() {
	verifyVtuFile("E:/SAM-file/vtuout000304.vtu");
	//verifyVtuFile("E:/SAM-file/dam_1_0_0.vtu");
	return 0;
}