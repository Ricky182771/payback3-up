// Generado por tools/py/vk_fields.py desde vulkan_core.h. No editar a mano.
#define VK_LIMITS(L) \
  L(uint32_t, maxImageDimension1D, 1) \
  L(uint32_t, maxImageDimension2D, 1) \
  L(uint32_t, maxImageDimension3D, 1) \
  L(uint32_t, maxImageDimensionCube, 1) \
  L(uint32_t, maxImageArrayLayers, 1) \
  L(uint32_t, maxTexelBufferElements, 1) \
  L(uint32_t, maxUniformBufferRange, 1) \
  L(uint32_t, maxStorageBufferRange, 1) \
  L(uint32_t, maxPushConstantsSize, 1) \
  L(uint32_t, maxMemoryAllocationCount, 1) \
  L(uint32_t, maxSamplerAllocationCount, 1) \
  L(VkDeviceSize, bufferImageGranularity, 1) \
  L(VkDeviceSize, sparseAddressSpaceSize, 1) \
  L(uint32_t, maxBoundDescriptorSets, 1) \
  L(uint32_t, maxPerStageDescriptorSamplers, 1) \
  L(uint32_t, maxPerStageDescriptorUniformBuffers, 1) \
  L(uint32_t, maxPerStageDescriptorStorageBuffers, 1) \
  L(uint32_t, maxPerStageDescriptorSampledImages, 1) \
  L(uint32_t, maxPerStageDescriptorStorageImages, 1) \
  L(uint32_t, maxPerStageDescriptorInputAttachments, 1) \
  L(uint32_t, maxPerStageResources, 1) \
  L(uint32_t, maxDescriptorSetSamplers, 1) \
  L(uint32_t, maxDescriptorSetUniformBuffers, 1) \
  L(uint32_t, maxDescriptorSetUniformBuffersDynamic, 1) \
  L(uint32_t, maxDescriptorSetStorageBuffers, 1) \
  L(uint32_t, maxDescriptorSetStorageBuffersDynamic, 1) \
  L(uint32_t, maxDescriptorSetSampledImages, 1) \
  L(uint32_t, maxDescriptorSetStorageImages, 1) \
  L(uint32_t, maxDescriptorSetInputAttachments, 1) \
  L(uint32_t, maxVertexInputAttributes, 1) \
  L(uint32_t, maxVertexInputBindings, 1) \
  L(uint32_t, maxVertexInputAttributeOffset, 1) \
  L(uint32_t, maxVertexInputBindingStride, 1) \
  L(uint32_t, maxVertexOutputComponents, 1) \
  L(uint32_t, maxTessellationGenerationLevel, 1) \
  L(uint32_t, maxTessellationPatchSize, 1) \
  L(uint32_t, maxTessellationControlPerVertexInputComponents, 1) \
  L(uint32_t, maxTessellationControlPerVertexOutputComponents, 1) \
  L(uint32_t, maxTessellationControlPerPatchOutputComponents, 1) \
  L(uint32_t, maxTessellationControlTotalOutputComponents, 1) \
  L(uint32_t, maxTessellationEvaluationInputComponents, 1) \
  L(uint32_t, maxTessellationEvaluationOutputComponents, 1) \
  L(uint32_t, maxGeometryShaderInvocations, 1) \
  L(uint32_t, maxGeometryInputComponents, 1) \
  L(uint32_t, maxGeometryOutputComponents, 1) \
  L(uint32_t, maxGeometryOutputVertices, 1) \
  L(uint32_t, maxGeometryTotalOutputComponents, 1) \
  L(uint32_t, maxFragmentInputComponents, 1) \
  L(uint32_t, maxFragmentOutputAttachments, 1) \
  L(uint32_t, maxFragmentDualSrcAttachments, 1) \
  L(uint32_t, maxFragmentCombinedOutputResources, 1) \
  L(uint32_t, maxComputeSharedMemorySize, 1) \
  L(uint32_t, maxComputeWorkGroupCount, 3) \
  L(uint32_t, maxComputeWorkGroupInvocations, 1) \
  L(uint32_t, maxComputeWorkGroupSize, 3) \
  L(uint32_t, subPixelPrecisionBits, 1) \
  L(uint32_t, subTexelPrecisionBits, 1) \
  L(uint32_t, mipmapPrecisionBits, 1) \
  L(uint32_t, maxDrawIndexedIndexValue, 1) \
  L(uint32_t, maxDrawIndirectCount, 1) \
  L(float, maxSamplerLodBias, 1) \
  L(float, maxSamplerAnisotropy, 1) \
  L(uint32_t, maxViewports, 1) \
  L(uint32_t, maxViewportDimensions, 2) \
  L(float, viewportBoundsRange, 2) \
  L(uint32_t, viewportSubPixelBits, 1) \
  L(size_t, minMemoryMapAlignment, 1) \
  L(VkDeviceSize, minTexelBufferOffsetAlignment, 1) \
  L(VkDeviceSize, minUniformBufferOffsetAlignment, 1) \
  L(VkDeviceSize, minStorageBufferOffsetAlignment, 1) \
  L(int32_t, minTexelOffset, 1) \
  L(uint32_t, maxTexelOffset, 1) \
  L(int32_t, minTexelGatherOffset, 1) \
  L(uint32_t, maxTexelGatherOffset, 1) \
  L(float, minInterpolationOffset, 1) \
  L(float, maxInterpolationOffset, 1) \
  L(uint32_t, subPixelInterpolationOffsetBits, 1) \
  L(uint32_t, maxFramebufferWidth, 1) \
  L(uint32_t, maxFramebufferHeight, 1) \
  L(uint32_t, maxFramebufferLayers, 1) \
  L(VkSampleCountFlags, framebufferColorSampleCounts, 1) \
  L(VkSampleCountFlags, framebufferDepthSampleCounts, 1) \
  L(VkSampleCountFlags, framebufferStencilSampleCounts, 1) \
  L(VkSampleCountFlags, framebufferNoAttachmentsSampleCounts, 1) \
  L(uint32_t, maxColorAttachments, 1) \
  L(VkSampleCountFlags, sampledImageColorSampleCounts, 1) \
  L(VkSampleCountFlags, sampledImageIntegerSampleCounts, 1) \
  L(VkSampleCountFlags, sampledImageDepthSampleCounts, 1) \
  L(VkSampleCountFlags, sampledImageStencilSampleCounts, 1) \
  L(VkSampleCountFlags, storageImageSampleCounts, 1) \
  L(uint32_t, maxSampleMaskWords, 1) \
  L(VkBool32, timestampComputeAndGraphics, 1) \
  L(float, timestampPeriod, 1) \
  L(uint32_t, maxClipDistances, 1) \
  L(uint32_t, maxCullDistances, 1) \
  L(uint32_t, maxCombinedClipAndCullDistances, 1) \
  L(uint32_t, discreteQueuePriorities, 1) \
  L(float, pointSizeRange, 2) \
  L(float, lineWidthRange, 2) \
  L(float, pointSizeGranularity, 1) \
  L(float, lineWidthGranularity, 1) \
  L(VkBool32, strictLines, 1) \
  L(VkBool32, standardSampleLocations, 1) \
  L(VkDeviceSize, optimalBufferCopyOffsetAlignment, 1) \
  L(VkDeviceSize, optimalBufferCopyRowPitchAlignment, 1) \
  L(VkDeviceSize, nonCoherentAtomSize, 1)
#define VK_FEATURES(F) \
  F(robustBufferAccess) \
  F(fullDrawIndexUint32) \
  F(imageCubeArray) \
  F(independentBlend) \
  F(geometryShader) \
  F(tessellationShader) \
  F(sampleRateShading) \
  F(dualSrcBlend) \
  F(logicOp) \
  F(multiDrawIndirect) \
  F(drawIndirectFirstInstance) \
  F(depthClamp) \
  F(depthBiasClamp) \
  F(fillModeNonSolid) \
  F(depthBounds) \
  F(wideLines) \
  F(largePoints) \
  F(alphaToOne) \
  F(multiViewport) \
  F(samplerAnisotropy) \
  F(textureCompressionETC2) \
  F(textureCompressionASTC_LDR) \
  F(textureCompressionBC) \
  F(occlusionQueryPrecise) \
  F(pipelineStatisticsQuery) \
  F(vertexPipelineStoresAndAtomics) \
  F(fragmentStoresAndAtomics) \
  F(shaderTessellationAndGeometryPointSize) \
  F(shaderImageGatherExtended) \
  F(shaderStorageImageExtendedFormats) \
  F(shaderStorageImageMultisample) \
  F(shaderStorageImageReadWithoutFormat) \
  F(shaderStorageImageWriteWithoutFormat) \
  F(shaderUniformBufferArrayDynamicIndexing) \
  F(shaderSampledImageArrayDynamicIndexing) \
  F(shaderStorageBufferArrayDynamicIndexing) \
  F(shaderStorageImageArrayDynamicIndexing) \
  F(shaderClipDistance) \
  F(shaderCullDistance) \
  F(shaderFloat64) \
  F(shaderInt64) \
  F(shaderInt16) \
  F(shaderResourceResidency) \
  F(shaderResourceMinLod) \
  F(sparseBinding) \
  F(sparseResidencyBuffer) \
  F(sparseResidencyImage2D) \
  F(sparseResidencyImage3D) \
  F(sparseResidency2Samples) \
  F(sparseResidency4Samples) \
  F(sparseResidency8Samples) \
  F(sparseResidency16Samples) \
  F(sparseResidencyAliased) \
  F(variableMultisampleRate) \
  F(inheritedQueries)
