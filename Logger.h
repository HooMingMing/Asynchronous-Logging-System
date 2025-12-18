#include <iostream>
#include <queue>
#include <string>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <fstream>
#include <atomic>
#include <chrono>
#include <sstream>
#include <vector>
#include <stdexcept>


//辅助函数——实现单个参数转换为字符串
template<typename T>
std::string to_string_helper(T&& arg) {
	std::ostringstream oss;
	oss << std::forward<T>(arg);
	return oss.str();
}

class LogQueue {
public:
	void push(const std::string& msg) {
		std::lock_guard<std::mutex> lock(mutex_);//RAII机制，类对象一旦构造好了自动加锁和类对象一旦析构解锁
		queue_.push(msg);
		cond_var_.notify_one();//通知等待的线程
	}


	bool pop(std::string& msg) {
		std::unique_lock<std::mutex> lock(mutex_);
		cond_var_.wait(lock, [this]() {
			return !queue_.empty() || is_shutdown_;
			});
		/*while (queue_.empty()) {cond_var_.wait(lock);}*///可以实现，但尽量不要用while，防止虚假唤醒

		//消费逻辑
		if (is_shutdown_ && queue_.empty()) {
			return false;//表示已经关闭且队列为空
		}

		
		msg = queue_.front();
		queue_.pop();
		return true;

	}
	void shutdown() {
		std::lock_guard<std::mutex> lock(mutex_);
		is_shutdown_ = true;
		cond_var_.notify_all();//通知所有等待的线程退出

	}

private:
	std::queue<std::string> queue_;
	std::mutex mutex_;//保证线程安全要加入互斥锁
	std::condition_variable cond_var_;//条件变量
	bool is_shutdown_ = false;

};

enum class LogLevel {
	INFO,DEBUG,WARNING,ERROR
};

class Logger {
public:
	Logger(const std::string& filename) :log_file_(filename, std::ios::out | std::ios::app)
		, exit_flag_(false) {
		if (!log_file_.is_open()) {
			throw std::runtime_error("Failed to open log file");
		}

		worker_thread_ = std::thread([this]() {
				std::string msg;
				while (log_queue_.pop(msg)) {
					log_file_ << msg << std::endl;
				}
			});
	}

	~Logger() {
		exit_flag_ = true;
		log_queue_.shutdown();
		if (worker_thread_.joinable()) {
			worker_thread_.join();
		}

		if (log_file_.is_open()) {
			log_file_.close();
		}
	}

	template<typename... Args>
	void log(LogLevel level,const std::string& format, Args&&... args) {              //注意：format是格式模板，Args是可变参数，所以是要用...表示多个值，
		std::string level_str;	
		switch (level)
		{
		case LogLevel::INFO:
			level_str = "[INFO] ";	
			break;
		case LogLevel::DEBUG:
			level_str = "[DEBUG] ";	
			break;
		case LogLevel::WARNING:
			level_str = "[WARNING] ";	
			break;
		case LogLevel::ERROR:
			level_str = "[ERROR] ";
			break;
		default:
			break;
		}
		log_queue_.push(level_str + formatMessage(format, std::forward<Args>(args)...));//注意：因为Args是右值引用（int&& ）但是args在外面是左值，我们通过std：：forward来实现转换
	}
private:
	template<typename... Args>
	std::string formatMessage(const std::string& format, Args&&... args) {
		std::vector<std::string> arg_strings = { to_string_helper(std::forward<Args>(args))... };
		std::ostringstream oss;
		size_t arg_index = 0;
		size_t pos = 0;
		size_t placeholder = format.find("{}", pos);
		while (placeholder != std::string::npos) {
			oss << format.substr(pos, placeholder - pos);
			if (arg_index < arg_strings.size()) {
				oss << arg_strings[arg_index++];
			}
			else {
				oss << "{}";
			}

			pos = placeholder + 2;
			placeholder = format.find("{}", pos);
		}

		oss << format.substr(pos);
		while (arg_index < arg_strings.size()) {
			oss << arg_strings[arg_index++];
		}
		return oss.str();
	}

	LogQueue log_queue_;
	std::thread worker_thread_;
	std::ofstream log_file_;
	std::atomic<bool> exit_flag_;
};