#ifndef MLP
#define MLP
#include <vector>
#include <cmath>
#include <random>
#include <fstream>
#include <filesystem>

class MLP_Parser {
public:
	MLP_Parser(const std::vector<int>& topology, double learningRate) {
		this->topology = topology;
		this->learningRate = learningRate;
		std::random_device rd;
		std::mt19937 gen(rd());
		std::uniform_real_distribution<> dis(-1.0, 1.0);

		activations.resize(topology.size());
		for (size_t i = 0; i < topology.size(); ++i) {
			activations[i].resize(topology[i], 0.0);
			if (i > 0) {
				biases.emplace_back(topology[i], 0.0);
				weights.emplace_back(topology[i], std::vector<double>(topology[i - 1]));
				for (int j = 0; j < topology[i]; ++j) {
					biases[i - 1][j] = dis(gen);
					for (int k = 0; k < topology[i - 1]; ++k) {
						weights[i - 1][j][k] = dis(gen);
					}
				}
			}
		}
	}
	std::vector<double> predict(const std::vector<double>& input) {
		activations[0] = input;
		for (size_t i = 1; i < topology.size(); ++i) {
			for (int j = 0; j < activations[i].size(); ++j) {
				double z = biases[i - 1][j];
				for (int k = 0; k < topology[i - 1]; ++k) {
					z += weights[i - 1][j][k] * activations[i - 1][k];
				}
				activations[i][j] = sigmoid(z);
			}
		}
		return activations.back();
	}
	void train(const std::vector<double>& inputs, const std::vector<double>& targets) {
		predict(inputs);
		std::vector<std::vector<double>> deltas(topology.size());
		deltas.back() = std::vector<double>(topology.back());
		for (int j = 0; j < topology.back(); ++j) {
			double error = targets[j] - activations.back()[j];
			deltas.back()[j] = error * sigmoidDerivative(activations.back()[j]);
		}
		for (size_t i = topology.size() - 1; i-- > 1;) {
			deltas[i] = std::vector<double>(topology[i]);
			for (int j = 0; j < topology[i]; ++j) {
				double error = 0.0;
				for (int k = 0; k < topology[i + 1]; ++k) {
					error += weights[i][k][j] * deltas[i + 1][k];
				}
				deltas[i][j] = error * sigmoidDerivative(activations[i][j]);
			}
		}
		for (size_t i = 0; i < weights.size(); ++i) {
			for (size_t j = 0; j < weights[i].size(); ++j) {
				for (size_t k = 0; k < weights[i][j].size(); ++k) {
					weights[i][j][k] += learningRate * deltas[i + 1][j] * activations[i][k];
				}
				biases[i][j] += learningRate * deltas[i + 1][j];
			}
		}
	}
	bool saveWeights(const std::filesystem::path& fileName) const {
		std::ofstream outFile(fileName, std::ios::binary);
		if (!outFile)
			return false;

		size_t numLayers = topology.size();
		outFile.write(reinterpret_cast<const char*>(&numLayers), sizeof(numLayers));
		outFile.write(reinterpret_cast<const char*>(topology.data()), numLayers * sizeof(int));

		for (const auto& layerWeights : weights) {
			for (const auto& neuronWeights : layerWeights) {
				outFile.write(reinterpret_cast<const char*>(neuronWeights.data()), neuronWeights.size() * sizeof(double));
			}
		}
		for (const auto& layerBiases : biases) {
			outFile.write(reinterpret_cast<const char*>(layerBiases.data()), layerBiases.size() * sizeof(double));
		}
		return static_cast<bool>(outFile);
	}

	bool loadWeights(const std::filesystem::path& filePath) {
		std::ifstream inFile(filePath, std::ios::binary);
		if (!inFile)
			return false;

		size_t numLayers = 0;
		inFile.read(reinterpret_cast<char*>(&numLayers), sizeof(numLayers));
		if (!inFile || numLayers != topology.size()) 
			return false;

		std::vector<int> savedTopology(numLayers);
		inFile.read(reinterpret_cast<char*>(savedTopology.data()), numLayers * sizeof(int));
		if (!inFile || savedTopology != topology) 
			return false;

		for (auto& layerWeights : weights) {
			for (auto& neuronWeights : layerWeights) {
				inFile.read(reinterpret_cast<char*>(neuronWeights.data()), neuronWeights.size() * sizeof(double));
			}
		}
		for (auto& layerBiases : biases) {
			inFile.read(reinterpret_cast<char*>(layerBiases.data()), layerBiases.size() * sizeof(double));
		}
		return static_cast<bool>(inFile);
	}
private:
	std::vector<int> topology;
	double learningRate;
	std::vector<std::vector<double>> activations;
	std::vector<std::vector<double>> biases;
	std::vector<std::vector<std::vector<double>>> weights;

	static double sigmoid(double z) {
		if (z < -500.0)
			z = -500.0;
		if (z > 500.0)
			z = 500.0;
		return 1.0 / (1.0 + std::exp(-z));
	}
	static double sigmoidDerivative(double activatedOutput) {
		return activatedOutput * (1.0 - activatedOutput);
	}
};

#endif
