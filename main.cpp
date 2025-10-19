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

			//qDebug() << "网格信息: 点数 =" << numberOfPoints << "单元数 =" << numberOfCells;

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
	//qDebug() << "开始解析点坐标数据...";
	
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
			//cout << xml.atEnd() << xml.hasError() << endl;

		}
		else if (token == QXmlStreamReader::EndElement && xml.name() == "Points") {
			return true;
		}
	}

	return false;
}
// 解析单元数据
bool OptimizedVtuReader::parseCells(QXmlStreamReader& xml, int numberOfCells, vtkSmartPointer<vtkUnstructuredGrid> grid) {
	//qDebug() << "开始解析单元数据...";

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

	//qDebug() << "开始解析点数据: Scalars=" << scalars << "Vectors=" << vectors;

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
	//qDebug() << "开始解析单元数据...";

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

	//qDebug() << getShortFileName(filePath) + " has been read successly size is:" << fileData.size() << "byte";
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
		if (cursor2 == end) return false; cursor2 = end;
		long long num_points_in_cell = curr_cursor2 - prev_cursor2;
		prev_cursor2 = curr_cursor2;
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

	//qDebug() << "解析" << dataType << "数据数组:" << name
	//	<< "类型:" << type << "格式:" << format
	//	<< "组件数:" << numberOfComponents
	//	<< "范围: [" << rangeMin << ", " << rangeMax << "]";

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

//----------------------------------读取测试模块---------------------------------------
//#include <vtkSmartPointer.h>
//#include <vtkUnstructuredGrid.h>
//#include <vtkPoints.h>
//#include <vtkCell.h>
//#include <vtkCellData.h>
//#include <vtkPointData.h>
//#include <vtkDataSetAttributes.h>
//#include <iostream>
//
//void printPointData(vtkUnstructuredGrid* grid) {
//	vtkPointData* pointData = grid->GetPointData();
//	int numArrays = pointData->GetNumberOfArrays();
//
//	std::cout << "\n=== Point Data (first 5 points) ===" << std::endl;
//	std::cout << "Number of point data arrays: " << numArrays << std::endl;
//
//	for (int i = 0; i < numArrays; i++) {
//		vtkDataArray* array = pointData->GetArray(i);
//		std::cout << "\nArray " << i << ": " << array->GetName()
//			<< " (components: " << array->GetNumberOfComponents() << ")" << std::endl;
//
//		for (int j = 0; j < 5 && j < array->GetNumberOfTuples(); j++) {
//			std::cout << "Point[" << j << "]: ";
//			for (int k = 0; k < array->GetNumberOfComponents(); k++) {
//				std::cout << array->GetComponent(j, k) << " ";
//			}
//			std::cout << std::endl;
//		}
//	}
//}
//
//void printCellData(vtkUnstructuredGrid* grid) {
//	vtkCellData* cellData = grid->GetCellData();
//	int numArrays = cellData->GetNumberOfArrays();
//
//	std::cout << "\n=== Cell Data (first 5 cells) ===" << std::endl;
//	std::cout << "Number of cell data arrays: " << numArrays << std::endl;
//
//	for (int i = 0; i < numArrays; i++) {
//		vtkDataArray* array = cellData->GetArray(i);
//		std::cout << "\nArray " << i << ": " << array->GetName()
//			<< " (components: " << array->GetNumberOfComponents() << ")" << std::endl;
//
//		for (int j = 0; j < 5 && j < array->GetNumberOfTuples(); j++) {
//			std::cout << "Cell[" << j << "]: ";
//			for (int k = 0; k < array->GetNumberOfComponents(); k++) {
//				std::cout << array->GetComponent(j, k) << " ";
//			}
//			std::cout << std::endl;
//		}
//	}
//}
//
//void verifyVtuFile(const QString& filename) {
//	OptimizedVtuReader reader;
//	vtkSmartPointer<vtkUnstructuredGrid> grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
//
//	std::cout << "Reading file: " << filename.toStdString() << std::endl;
//	reader.readVtuFile(filename, grid);
//
//	std::cout << "\n----------------- Verification Start -----------------------" << std::endl;
//
//	// 1. Verify point coordinates
//	int numPoints = grid->GetNumberOfPoints();
//	vtkSmartPointer<vtkPoints> points = grid->GetPoints();
//
//	std::cout << "\n=== Point Coordinates ===" << std::endl;
//	std::cout << "Total points: " << numPoints << std::endl;
//	std::cout << "First 5 point coordinates:" << std::endl;
//
//	for (int i = 0; i < 5 && i < numPoints; i++) {
//		double point[3];
//		points->GetPoint(i, point);
//		std::cout << "Point[" << i << "]: "
//			<< point[0] << ", " << point[1] << ", " << point[2] << std::endl;
//	}
//
//	// 2. Verify cell connectivity
//	int numCells = grid->GetNumberOfCells();
//
//	std::cout << "\n=== Cell Connectivity ===" << std::endl;
//	std::cout << "Total cells: " << numCells << std::endl;
//	std::cout << "First 5 cell types and point IDs:" << std::endl;
//
//	for (int i = 0; i < 5 && i < numCells; i++) {
//		vtkCell* cell = grid->GetCell(i);
//		std::cout << "Cell[" << i << "]: ";
//		std::cout << "Type: " << cell->GetClassName()
//			<< " (VTK type ID: " << cell->GetCellType() << "), ";
//		std::cout << "Point IDs: ";
//
//		for (int j = 0; j < cell->GetNumberOfPoints(); j++) {
//			std::cout << cell->GetPointId(j);
//			if (j < cell->GetNumberOfPoints() - 1) {
//				std::cout << ", ";
//			}
//		}
//		std::cout << std::endl;
//	}
//
//	// 3. Verify point data
//	printPointData(grid);
//
//	// 4. Verify cell data
//	printCellData(grid);
//
//	std::cout << "\n----------------- Verification Complete -----------------------" << std::endl;
//}

//int main() {
//	//verifyVtuFile("E:/SAM-file/vtuout000304.vtu");
//	//verifyVtuFile("E:/SAM-file/dam_1_0_0.vtu");
//	vtkSmartPointer<vtkUnstructuredGrid> grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
//
//
//
//
//
//	return 0;
//}




//--------------------------------多线程渲染测试模块--------------------------------------
// AnimationTimerCallback 类
//class AnimationTimerCallback : public vtkCommand {
//public:
//	static AnimationTimerCallback* New() {
//		return new AnimationTimerCallback;
//	}
//
//	// 【核心修改】在这里设置活动标量
//	void Execute(vtkObject* caller, unsigned long eventId, void* callData) override {
//		this->CurrentFrameIndex = (this->CurrentFrameIndex + 1) % this->Grids->size();
//		vtkDataSet* currentGrid = (*this->Grids)[this->CurrentFrameIndex];
//
//		// --- 新增代码 ---
//		// 在将数据送入Mapper之前，确保当前Grid的活动标量是正确的
//		if (currentGrid->GetPointData()->GetArray(this->ScalarArrayName.c_str())) {
//			currentGrid->GetPointData()->SetActiveScalars(this->ScalarArrayName.c_str());
//		}
//		else if (currentGrid->GetCellData()->GetArray(this->ScalarArrayName.c_str())) {
//			currentGrid->GetCellData()->SetActiveScalars(this->ScalarArrayName.c_str());
//		}
//		// --- 新增代码结束 ---
//
//		this->Mapper->SetInputData(currentGrid);
//		this->TextActor->SetInput((*this->FileNames)[this->CurrentFrameIndex].c_str());
//		this->RenderWindow->Render();
//	}
//
//	// 【修改】更新 SetData 函数以接收数组名称
//	void SetData(
//		std::vector<vtkSmartPointer<vtkDataSet>>* grids,
//		const std::vector<std::string>* fileNames,
//		vtkDataSetMapper* mapper,
//		vtkTextActor* textActor,
//		vtkRenderWindow* renderWindow,
//		const std::string& scalarArrayName) { // <-- 新增参数
//		this->Grids = grids;
//		this->FileNames = fileNames;
//		this->Mapper = mapper;
//		this->TextActor = textActor;
//		this->RenderWindow = renderWindow;
//		this->ScalarArrayName = scalarArrayName; // <-- 保存数组名称
//	}
//
//private:
//	int CurrentFrameIndex = 0;
//	std::vector<vtkSmartPointer<vtkDataSet>>* Grids = nullptr;
//	const std::vector<std::string>* FileNames = nullptr;
//	vtkDataSetMapper* Mapper = nullptr;
//	vtkTextActor* TextActor = nullptr;
//	vtkRenderWindow* RenderWindow = nullptr;
//	std::string ScalarArrayName; // <-- 新增成员变量
//};
//
//void animateGrids(
//	std::vector<vtkSmartPointer<vtkDataSet>>& grids,
//	const std::vector<std::string>& fileNames,
//	double globalMin, double globalMax,
//	const char* scalarBarTitle) {
//	if (grids.empty()) {
//		std::cout << "No grids to animate." << std::endl;
//		return;
//	}
//
//	vtkSmartPointer<vtkRenderer> renderer = vtkSmartPointer<vtkRenderer>::New();
//	renderer->SetBackground(0.1, 0.2, 0.4);
//	vtkSmartPointer<vtkRenderWindow> renderWindow = vtkSmartPointer<vtkRenderWindow>::New();
//	renderWindow->AddRenderer(renderer);
//	renderWindow->SetSize(1000, 800);
//	renderWindow->SetWindowName("VTK Animation Player");
//	vtkSmartPointer<vtkRenderWindowInteractor> interactor = vtkSmartPointer<vtkRenderWindowInteractor>::New();
//	interactor->SetRenderWindow(renderWindow);
//
//	vtkSmartPointer<vtkDataSetMapper> mapper = vtkSmartPointer<vtkDataSetMapper>::New();
//	mapper->SetInputData(grids[0]);
//	mapper->SetScalarRange(globalMin, globalMax);
//
//	vtkSmartPointer<vtkColorTransferFunction> ctf = vtkSmartPointer<vtkColorTransferFunction>::New();
//	ctf->AddRGBPoint(globalMin, 0.2, 0.2, 1.0); // 蓝色
//	ctf->AddRGBPoint((globalMin + globalMax) / 2.0, 1.0, 1.0, 1.0); // 白色
//	ctf->AddRGBPoint(globalMax, 1.0, 0.2, 0.2); // 红色
//	mapper->SetLookupTable(ctf);
//
//	if (grids[0]->GetPointData()->GetScalars()) {
//		mapper->SetScalarModeToUsePointData();
//		mapper->SelectColorArray(grids[0]->GetPointData()->GetScalars()->GetName());
//	}
//	else if (grids[0]->GetCellData()->GetScalars()) {
//		mapper->SetScalarModeToUseCellData();
//		mapper->SelectColorArray(grids[0]->GetCellData()->GetScalars()->GetName());
//	}
//
//	vtkSmartPointer<vtkActor> actor = vtkSmartPointer<vtkActor>::New();
//	actor->SetMapper(mapper);
//	renderer->AddActor(actor);
//
//	vtkSmartPointer<vtkScalarBarActor> scalarBar = vtkSmartPointer<vtkScalarBarActor>::New();
//	scalarBar->SetLookupTable(mapper->GetLookupTable());
//	scalarBar->SetTitle(scalarBarTitle);
//	scalarBar->SetNumberOfLabels(5);
//	renderer->AddActor2D(scalarBar);
//
//	vtkSmartPointer<vtkTextActor> textActor = vtkSmartPointer<vtkTextActor>::New();
//	textActor->SetInput(fileNames[0].c_str());
//	textActor->GetTextProperty()->SetFontSize(16);
//	textActor->GetTextProperty()->SetColor(1.0, 1.0, 1.0);
//	textActor->SetPosition(20, 20);
//	renderer->AddActor2D(textActor);
//
//	vtkSmartPointer<AnimationTimerCallback> callback = vtkSmartPointer<AnimationTimerCallback>::New();
//	callback->SetData(&grids, &fileNames, mapper, textActor, renderWindow, std::string(scalarBarTitle));
//
//	interactor->AddObserver(vtkCommand::TimerEvent, callback);
//	interactor->Initialize();
//	interactor->CreateRepeatingTimer(100);
//
//	std::cout << "\nStarting animation... Close the window to stop." << std::endl;
//	renderWindow->Render();
//	interactor->Start();
//}
//
//std::pair<double, double> calculateGlobalScalarRange(
//	const std::vector<vtkSmartPointer<vtkDataSet>>& grids,
//	std::string& determinedArrayName)
//{
//	if (grids.empty()) {
//		return std::make_pair(0.0, 0.0);
//	}
//
//	// --- 1. 首先，在主线程中确定要使用的数组名称 ---
//	const char* arrayName = nullptr;
//	if (grids[0]->GetPointData()->GetNumberOfArrays() > 0) {
//		arrayName = grids[0]->GetPointData()->GetArray(0)->GetName();
//	}
//	else if (grids[0]->GetCellData()->GetNumberOfArrays() > 0) {
//		arrayName = grids[0]->GetCellData()->GetArray(0)->GetName();
//	}
//	else {
//
//		return std::make_pair(0.0, 0.0);
//	}
//	determinedArrayName = arrayName;
//	std::cout << "\n--- Calculating Global Scalar Range from loaded data ('" << determinedArrayName << "') ---" << std::endl;
//
//	// --- 2. 定义并行任务 (Worker Lambda) ---
//	//   [&] 捕获外部变量(grids, arrayName)的引用
//	auto worker = [&](size_t start, size_t end) -> std::pair<double, double> {
//		double localMin = std::numeric_limits<double>::max();
//		double localMax = std::numeric_limits<double>::lowest();
//
//		for (size_t i = start; i < end; ++i) {
//			vtkDataSet* grid = grids[i];
//
//			// 【关键修正】: 在循环内部为当前 grid 获取 dataArray
//			vtkDataArray* dataArray = grid->GetPointData()->GetArray(arrayName);
//			if (!dataArray) {
//				dataArray = grid->GetCellData()->GetArray(arrayName);
//			}
//
//			// 现在可以安全地使用 dataArray
//			if (dataArray) {
//				double range[2];
//				dataArray->GetRange(range);
//				localMin = std::min(localMin, range[0]);
//				localMax = std::max(localMax, range[1]);
//			}
//		}
//		return { localMin, localMax };
//	};
//
//	// --- 3. 分发任务到线程池 ---
//	unsigned int num_threads = std::thread::hardware_concurrency();
//	if (grids.size() < num_threads) {
//		num_threads = grids.size();
//	}
//	std::vector<std::future<std::pair<double, double>>> futures;
//	size_t start_index = 0;
//
//	for (unsigned int i = 0; i < num_threads; ++i) {
//		size_t files_for_this_thread = grids.size() / num_threads + (i < grids.size() % num_threads ? 1 : 0);
//		if (files_for_this_thread == 0) continue;
//		size_t end_index = start_index + files_for_this_thread;
//		futures.push_back(std::async(std::launch::async, worker, start_index, end_index));
//		start_index = end_index;
//	}
//
//	// --- 4. 收集并合并结果 (Reduction) ---
//	double globalMin = std::numeric_limits<double>::max();   // 【改进】: 只在这里定义一次
//	double globalMax = std::numeric_limits<double>::lowest(); // 【改进】: 只在这里定义一次
//
//	for (auto& f : futures) {
//		auto local_range = f.get(); // f.get()会等待线程完成并返回结果
//		globalMin = std::min(globalMin, local_range.first);
//		globalMax = std::max(globalMax, local_range.second);
//	}
//
//	std::cout << "--------------------------------------------------------" << std::endl;
//	return { globalMin, globalMax };
//}
//
//std::string getShortFileName(const std::string& filePath) {
//	size_t last_slash_pos = filePath.find_last_of("/\\");
//	if (std::string::npos != last_slash_pos) { return filePath.substr(last_slash_pos + 1); }
//	return filePath;
//}
//
//std::mutex g_cout_mutex;
//void print_safe(const std::string& message) {
//	std::lock_guard<std::mutex> lock(g_cout_mutex);
//	cout << message << endl;
//}
//
//struct FileReadResult {
//	std::string filePath;
//	vtkSmartPointer<vtkUnstructuredGrid> grid;
//	bool operator<(const FileReadResult& other) const { return filePath < other.filePath; }
//};
//
//void load_files_worker(const std::vector<std::string>& files_to_process, std::vector<FileReadResult>& results) {
//	for (const auto& filePath : files_to_process) {
//		print_safe("Thread [" + std::to_string(std::hash<std::thread::id>()(std::this_thread::get_id())) + "] processing: " + getShortFileName(filePath));
//		OptimizedVtuReader myReader;
//		auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
//		if (myReader.readVtuFile(filePath.c_str(), grid)) {
//			if (grid && grid->GetNumberOfPoints() > 0) {
//				results.push_back({ filePath, grid });
//			}
//			else {
//				print_safe("Warning: Grid is empty for " + filePath);
//			}
//		}
//		else {
//			print_safe("Warning: Failed to read file with custom reader: " + filePath);
//		}
//	}
//}
//
//int main() {
//	std::vector<std::string> vtkFilePaths;
//	// 请确保将路径修改为您的文件实际存放的位置
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000000.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000152.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000304.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000454.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000604.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000754.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout000904.vtu");
//	vtkFilePaths.push_back("E:/SAM-file/vtuout001054.vtu");
//	// ... 在此添加其他文件路径 ...
//
//	if (vtkFilePaths.empty()) { cout << "No .vtk files specified." << endl; return 0; }
//	std::sort(vtkFilePaths.begin(), vtkFilePaths.end());
//	cout << "Found " << vtkFilePaths.size() << " VTK files to process." << endl << endl;
//
//	// --- 单线程基准测试 ---
//	cout << "--- Starting Single-Threaded Benchmark (with new high-performance reader) ---" << endl;
//	auto start_time_st = std::chrono::high_resolution_clock::now();
//	std::vector<FileReadResult> single_thread_results;
//	for (const auto& filePath : vtkFilePaths) {
//		cout << "Reading: " << getShortFileName(filePath) << "..." << endl;
//		OptimizedVtuReader myReader;
//		auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
//		if (myReader.readVtuFile(QString(filePath.c_str()), grid)) {
//			if (grid && grid->GetNumberOfPoints() > 0) {
//				single_thread_results.push_back({ filePath, grid });
//			}
//		}
//	}
//	auto end_time_st = std::chrono::high_resolution_clock::now();
//	std::chrono::duration<double> duration_st = end_time_st - start_time_st;
//	cout << "--- Single-Threaded Benchmark Finished ---" << endl;
//	cout << "Successfully loaded " << single_thread_results.size() << " datasets." << endl;
//	cout << "Time taken: " << duration_st.count() << " seconds." << endl << endl;
//
//	// --- 多线程性能测试 ---
//	cout << "--- Starting Multi-Threaded Performance Test ---" << endl;
//	auto start_time_mt = std::chrono::high_resolution_clock::now();
//	unsigned int num_threads = std::thread::hardware_concurrency();
//	if (num_threads == 0) num_threads = 2;
//	num_threads = std::min(num_threads, (unsigned int)vtkFilePaths.size());
//	print_safe("Using " + std::to_string(num_threads) + " threads.");
//	std::vector<std::thread> threads;
//	std::vector<std::vector<FileReadResult>> results_per_thread(num_threads);
//	size_t start_index = 0;
//	for (unsigned int i = 0; i < num_threads; ++i) {
//		size_t files_for_this_thread = vtkFilePaths.size() / num_threads + (i < vtkFilePaths.size() % num_threads ? 1 : 0);
//		size_t end_index = start_index + files_for_this_thread;
//		std::vector<std::string> files_subset(vtkFilePaths.begin() + start_index, vtkFilePaths.begin() + end_index);
//		threads.push_back(std::thread(load_files_worker, files_subset, std::ref(results_per_thread[i])));
//		start_index = end_index;
//	}
//	for (auto& t : threads) { t.join(); }
//	std::vector<FileReadResult> multi_thread_results;
//	for (const auto& thread_results : results_per_thread) {
//		multi_thread_results.insert(multi_thread_results.end(), thread_results.begin(), thread_results.end());
//	}
//	auto end_time_mt = std::chrono::high_resolution_clock::now();
//	std::chrono::duration<double> duration_mt = end_time_mt - start_time_mt;
//	cout << "--- Multi-Threaded Test Finished ---" << endl;
//	cout << "Successfully loaded " << multi_thread_results.size() << " datasets." << endl;
//	cout << "Time taken: " << duration_mt.count() << " seconds." << endl << endl;
//
//	// --- 总结与可视化 ---
//	cout << "================= Performance Summary =================" << endl;
//	cout << "Single-Threaded Time: " << duration_st.count() << " s" << endl;
//	cout << "Multi-Threaded Time:  " << duration_mt.count() << " s" << endl;
//	if (duration_mt.count() > 1e-9) {
//		double speedup = duration_st.count() / duration_mt.count();
//		cout.precision(2);
//		cout << "Speedup: " << std::fixed << speedup << "x" << endl;
//	}
//	cout << "=====================================================" << endl << endl;
//
//	std::sort(multi_thread_results.begin(), multi_thread_results.end());
//	std::vector<vtkSmartPointer<vtkDataSet>> allGrids;
//	std::vector<std::string> shortFileNames;
//	for (const auto& res : multi_thread_results) {
//		allGrids.push_back(res.grid);
//		shortFileNames.push_back(getShortFileName(res.filePath));
//	}
//
//	if (!allGrids.empty()) {
//		std::string scalarBarTitle;
//		std::pair<double, double> globalRange = calculateGlobalScalarRange(allGrids, scalarBarTitle);
//		animateGrids(allGrids, shortFileNames, globalRange.first, globalRange.second, scalarBarTitle.c_str());
//	}
//	else {
//		cout << "No datasets were loaded, cannot start visualization." << endl;
//	}
//
//	cout << "\nAnimation window closed. Exiting program." << endl;
//	return 0;
//}