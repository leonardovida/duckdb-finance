void RegisterFinanceAggregates(ExtensionLoader &loader) {
	RegisterValueAtKeyAggregates(loader);
	RegisterTechnicalAggregates(loader);
	RegisterTechnicalVolumeIndicators(loader);
	RegisterTechnicalSignals(loader);
	RegisterOrderFlowIndicators(loader);
	RegisterMarketVolumeAggregates(loader);
	RegisterBarAggregates(loader);
	AggregateFunctionSet sortino_set(FinanceFunctionName("fin_sortino"));
	auto sortino = UnaryDoubleAggregate<SortinoState, SortinoOperation>("fin_sortino");
	sortino.SetStateClusterUpdateCallback(
	    FinClusterUpdate<SortinoSimpleUpdate, AggregateFunction::UnaryScatterUpdate<SortinoState, double, SortinoOperation>>);
	sortino.SetOrderDependent(AggregateOrderDependent::NOT_ORDER_DEPENDENT);
	sortino_set.AddFunction(sortino);
	auto sortino_mar =
	    BinaryDoubleAggregate<SortinoState, double, SortinoWithMAROperation>("fin_sortino", FinanceLogicalType(LogicalTypeId::DOUBLE));
	sortino_mar.SetOrderDependent(AggregateOrderDependent::NOT_ORDER_DEPENDENT);
	sortino_set.AddFunction(sortino_mar);
	auto sortino_mar_annualization =
	    TernaryDoubleAggregate<SortinoState, double, double, double, SortinoWithMARAnnualizationOperation>(
	        "fin_sortino", FinanceLogicalType(LogicalTypeId::DOUBLE), FinanceLogicalType(LogicalTypeId::DOUBLE), FinanceLogicalType(LogicalTypeId::DOUBLE));
	sortino_mar_annualization.SetOrderDependent(AggregateOrderDependent::NOT_ORDER_DEPENDENT);
	sortino_set.AddFunction(sortino_mar_annualization);
	FinanceRegisterFunction(loader, std::move(sortino_set));

	FinRegisterSet(loader, "fin_ewma_variance",
	               {FinWindowAggregate<EWMAState, EWMAOperation<false>>("fin_ewma_variance", FinDoubles(1)),
	                FinWindowAggregate<EWMAState, EWMAOperation<false>>("fin_ewma_variance", FinDoubles(2)),
	                FinWindowAggregate<EWMAState, EWMAOperation<false>>("fin_ewma_variance", FinDoubles(3))});
	FinRegisterSet(loader, "fin_ewma_vol",
	               {FinWindowAggregate<EWMAState, EWMAOperation<true>>("fin_ewma_vol", FinDoubles(1)),
	                FinWindowAggregate<EWMAState, EWMAOperation<true>>("fin_ewma_vol", FinDoubles(2)),
	                FinWindowAggregate<EWMAState, EWMAOperation<true>>("fin_ewma_vol", FinDoubles(3))});
	FinRegisterSet(loader, "fin_bipower_variation",
	               {FinWindowAggregate<BipowerVariationState, BipowerVariationOperation>("fin_bipower_variation",
	                                                                                     FinDoubles(1)),
	                FinWindowAggregate<BipowerVariationState, BipowerVariationOperation>("fin_bipower_variation",
	                                                                                     FinDoubles(2))});

	RegisterReturnsRiskAggregates(loader);
	RegisterRatioAggregates(loader);
	RegisterStatisticsAggregates(loader);
	RegisterInferenceAggregates(loader);
	RegisterOptionSurfaceAggregates(loader);
}
