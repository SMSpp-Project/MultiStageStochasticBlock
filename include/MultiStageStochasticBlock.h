/*--------------------------------------------------------------------------*/
/*----------------- File MultiStageStochasticBlock.h -----------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Header file of MultiStageStochasticBlock, a class for representing a
 * multi-stage stochastic programming problem as an aggregation of
 * TwoStageStochasticBlock.
 *
 * \author Antonio Frangioni \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 *
 * \author Donato Meoli \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 *
 * \copyright &copy; by Antonio Frangioni and Donato Meoli
 */
/*--------------------------------------------------------------------------*/
/*----------------------------- DEFINITIONS --------------------------------*/
/*--------------------------------------------------------------------------*/

#ifndef __MultiStageStochasticBlock
#define __MultiStageStochasticBlock
                      /* self-identification: #endif at the end of the file */

/*--------------------------------------------------------------------------*/
/*------------------------------ INCLUDES ----------------------------------*/
/*--------------------------------------------------------------------------*/

#include "TwoStageStochasticBlock.h"

#include <exception>    // std::exception_ptr (per-thread errors)
#include <mutex>        // guard the first per-thread exception
#include <system_error> // a thread that cannot be created
#include <thread>       // parallel inner-Block construction

// MSSB consumes only the abstract MultiStageScenarioGenerator (declared in
// ScenarioGenerator.h, pulled in via TwoStageStochasticBlock.h), not any
// concrete generator: the shared scenario tree is read through the generic
// View interface (root_view() / View::descend()).

/*--------------------------------------------------------------------------*/
/*----------------------------- NAMESPACE ----------------------------------*/
/*--------------------------------------------------------------------------*/

/// namespace for the Structured Modeling System++ (SMS++)
namespace SMSpp_di_unipi_it {

/*--------------------------------------------------------------------------*/
/*------------------ CLASS MultiStageStochasticBlock -----------------------*/
/*--------------------------------------------------------------------------*/
/*--------------------------- GENERAL NOTES --------------------------------*/
/*--------------------------------------------------------------------------*/
/// MultiStageStochasticBlock, a multi-stage stochastic problem
/** The MultiStageStochasticBlock represents a multi-stage stochastic
 * programming problem built as an aggregation of TwoStageStochasticBlock, in
 * the same way a multi-stage scenario tree is obtained by recursively nesting
 * two-stage subtrees.
 *
 * The class derives from TwoStageStochasticBlock and reuses all its machinery:
 * its inner sub-Blocks (v_Block) are one TwoStageStochasticBlock per
 * outer-stage scenario, and the inherited code that builds the
 * non-anticipativity constraints, weighs the objectives and reads/writes the
 * Solution works unchanged once two small things are specialized:
 *
 * - the here-and-now AbstractPath are resolved one level deeper, against the
 *   representative scenario sub-Block of each inner TwoStageStochasticBlock,
 *   where the first-stage variables physically live (overriding
 *   get_first_stage_block());
 *
 * - the weights of the Objective of the sub-Block [see
 *   Block::set_objective_weight()] are the outer-stage scenario
 *   probabilities, which times those of the leaves of each inner
 *   TwoStageStochasticBlock are the joint probabilities.
 *
 * Each inner TwoStageStochasticBlock already enforces non-anticipativity over
 * its own here-and-now variables; the MultiStageStochasticBlock adds an outer
 * layer of non-anticipativity that ties the first-stage (root) here-and-now
 * variables across all of them. Because the inherited
 * TwoStageStochasticBlockSolution recursively saves the Solution of each
 * sub-Block (here a TwoStageStochasticBlockSolution in turn), the whole tree
 * is serialized, solved and read back with no dedicated Solution class.
 *
 * For a three-stage problem the first stage holds the common here-and-now
 * decisions, the second stage holds one TwoStageStochasticBlock per outer
 * scenario, and the third stage holds the recourse decisions in the leaves of
 * each inner two-stage subtree. Deeper trees are obtained by letting the inner
 * sub-Blocks be themselves MultiStageStochasticBlock. */

 class MultiStageStochasticBlock : public TwoStageStochasticBlock {

/*--------------------------------------------------------------------------*/
/*----------------------- PUBLIC PART OF THE CLASS -------------------------*/
/*--------------------------------------------------------------------------*/

 public:

/*--------------------------------------------------------------------------*/
/*-------- CONSTRUCTING AND DESTRUCTING MultiStageStochasticBlock ----------*/
/*--------------------------------------------------------------------------*/
 /** @name Constructing and destructing MultiStageStochasticBlock
  *  @{ */

 /// constructor: takes the \p father Block (default nullptr, void ctor)

 explicit MultiStageStochasticBlock( Block * father = nullptr )
  : TwoStageStochasticBlock( father ) {}

/*--------------------------------------------------------------------------*/
 /// destructor: releases the shared scenario tree, if any
 /** The per-inner-Block views into the tree are owned (and deleted) by the
  * inner TwoStageStochasticBlock themselves; they never dereference the tree
  * at destruction, so releasing it here is safe regardless of order. */

 virtual ~MultiStageStochasticBlock() { delete f_scenario_tree; }

/*--------------------------------------------------------------------------*/
 /// de-serialize a MultiStageStochasticBlock out of netCDF::NcGroup
 /** The method de-serializes a MultiStageStochasticBlock. Besides the
  * mandatory "type" attribute of any :Block, the group must contain:
  *
  * - NumberSubBlocks: dimension with the number L of inner
  *   TwoStageStochasticBlock (one per outer-stage scenario);
  *
  * - Block_0, ..., Block_{L-1}: groups, each a TwoStageStochasticBlock in
  *   factory format;
  *
  * - SubBlockProbabilities (optional): a netCDF::NcDouble variable indexed
  *   over NumberSubBlocks with the outer-stage scenario probabilities, which
  *   are the weights of the Objective of the sub-Block; if absent the inner
  *   objectives are summed as they are;
  *
  * - StaticAbstractPath (optional): the AbstractPath to the first-stage
  *   (here-and-now) static variables, given relative to the representative
  *   scenario sub-Block of each inner TwoStageStochasticBlock;
  *
  * - DynamicAbstractPath (optional): currently not supported.
  *
  * When the inner Blocks are given in factory format, the extra
  * Configuration of the BlockConfig, if it is a SimpleConfiguration< int >
  * with value N > 1, has them built on N threads (EXPERIMENTAL), otherwise
  * they are built one after the other. Since it is read here, it has effect
  * only if the BlockConfig is set before the Block is de-serialized, e.g.,
  * by the argument f of new_Block( netCDF::NcGroup ).
  *
  * @param group A netCDF::NcGroup holding the data describing this
  *              MultiStageStochasticBlock.
  */

 void deserialize( const netCDF::NcGroup & group ) override {
  Index n_sub_blocks = 0;
  deserialize_dim( group , "NumberSubBlocks" , n_sub_blocks , false );

  if( n_sub_blocks == 0 )
   throw(std::invalid_argument( "MultiStageStochasticBlock::deserialize: "
    "'NumberSubBlocks' must be positive." ) );

  f_number_scenarios = n_sub_blocks;

  v_Block.reserve( f_number_scenarios );

  // Two input formats are supported, chosen by the presence of a single
  // "ScenarioGenerator" subgroup:
  //
  // - SHARED-TREE (preferred): the subgroup holds the whole scenario tree (a
  //   MultiStageDiscreteScenarioSet). The outer-stage scenarios are the
  //   children of its root, their probabilities are the outer-stage weights,
  //   and each inner Block is handed a read-only view onto its own outer node
  //   (before deserialization) from which it draws its inner scenarios; the
  //   inner Block_l groups carry only the model template (no per-Block
  //   DiscreteScenarioSet).
  //
  // - BAKED (legacy): each inner Block_l is a self-contained
  //   TwoStageStochasticBlock with its own DiscreteScenarioSet, and the
  //   outer-stage weights are read from "SubBlockProbabilities".
  auto sg_group = group.getGroup( "ScenarioGenerator" );

  if( ! sg_group.isNull() ) {
   auto * sg = ScenarioGenerator::new_ScenarioGenerator( sg_group );
   f_scenario_tree = dynamic_cast< MultiStageScenarioGenerator * >( sg );
   if( ! f_scenario_tree ) {
    delete sg;
    throw(std::logic_error( "MultiStageStochasticBlock::deserialize: the "
     "'ScenarioGenerator' is not a MultiStageScenarioGenerator." ) );
   }

   // a View pinned at the root: its pool are the outer-stage (first-stage)
   // realizations; a clone of it moved down with descend() is the View
   // pinned at the outer scenario currently selected, whose pool are that
   // scenario's inner realizations. The MSSB consumes only this general
   // MultiStageScenarioGenerator interface, not the concrete type.
   auto root = f_scenario_tree->root_view();
   const Index L = root->get_support_size();
   if( L != f_number_scenarios )
    throw(std::invalid_argument(
     "MultiStageStochasticBlock::deserialize: the scenario tree root has " +
     std::to_string( L ) + " children but NumberSubBlocks is " +
     std::to_string( f_number_scenarios ) + "." ) );

   f_sub_block_probabilities.resize( f_number_scenarios );

   // build each inner Block, handing it the View onto its outer node *before*
   // deserialization so it draws its scenarios from the shared tree
   for( Index l = 0 ; l < f_number_scenarios ; ++l ) {
    f_sub_block_probabilities[ l ] =                     // P(s_l)
     root->get_current_scenario_probability();

    auto sub_group = group.getGroup( "Block_" + std::to_string( l ) );
    if( sub_group.isNull() )
     throw(std::logic_error( "MultiStageStochasticBlock::deserialize: group "
      "'Block_" + std::to_string( l ) + "' not found." ) );

    auto type_att = sub_group.getAtt( "type" );
    if( type_att.isNull() )
     throw(std::logic_error( "MultiStageStochasticBlock::deserialize: "
      "'Block_" + std::to_string( l ) + "' has no 'type' attribute." ) );
    std::string type;
    type_att.getValues( type );

    auto * tssb = dynamic_cast< TwoStageStochasticBlock * >(
                                       new_Block( type , this ) );
    if( ! tssb )
     throw(std::logic_error( "MultiStageStochasticBlock::deserialize: "
      "'Block_" + std::to_string( l ) +
      "' is not a TwoStageStochasticBlock." ) );

    // the inner Block gets a View of its own, so that the root one stays
    // where it is and the L of them are independent of one another
    auto inner_view = root->clone();
    if( ! inner_view->descend() )
     throw(std::logic_error( "MultiStageStochasticBlock::deserialize: outer "
      "node " + std::to_string( l ) +
      " has no inner stage (it is a leaf)." ) );
    tssb->set_scenario_generator( inner_view.release() );
    tssb->deserialize( sub_group );
    v_Block.push_back( tssb );

    if( l + 1 < f_number_scenarios )
     root->next_scenario();
   }
  }
  else {
   // de-serialize the inner TwoStageStochasticBlock, one per outer scenario,
   // on as many threads as the extra Configuration of the BlockConfig says
   // (EXPERIMENTAL): indexed writes into a pre-sized v_Block, no shared
   // mutable state besides the netCDF group
   int n_thr = 0;
   if( f_BlockConfig )
    if( auto * thc = dynamic_cast< SimpleConfiguration< int > * >(
                                    f_BlockConfig->f_extra_Configuration ) )
     n_thr = thc->f_value;

   auto build_one = [ & ]( Index i ) -> Block * {
    auto sub_group = group.getGroup( "Block_" + std::to_string( i ) );
    if( sub_group.isNull() )
     throw(std::logic_error( "MultiStageStochasticBlock::deserialize: group "
      "'Block_" + std::to_string( i ) + "' not found." ) );
    auto * sub_block = new_Block( sub_group , this );
    if( ! dynamic_cast< TwoStageStochasticBlock * >( sub_block ) )
     throw(std::logic_error( "MultiStageStochasticBlock::deserialize: "
      "sub-Block 'Block_" + std::to_string( i ) +
      "' is not a TwoStageStochasticBlock." ) );
    return( sub_block );
    };

   if( n_thr <= 1 ) {                        // serial (default)
    for( Index i = 0 ; i < f_number_scenarios ; ++i )
     v_Block.push_back( build_one( i ) );
    }
   else {                                    // parallel (EXPERIMENTAL)
    v_Block.assign( f_number_scenarios , nullptr );
    std::exception_ptr err;
    std::mutex err_mx;
    auto chunk = [ & ]( int t ) {
     try {
      for( Index i = static_cast< Index >( t ) ; i < f_number_scenarios ;
           i += static_cast< Index >( n_thr ) )
       v_Block[ i ] = build_one( i );
      }
     catch( ... ) {
      std::lock_guard< std::mutex > lk( err_mx );
      if( ! err ) err = std::current_exception();
      }
     };
    // the chunks whose thread cannot be created (std::system_error) are
    // built here, once the threads that have been are started
    std::vector< std::thread > pool;
    pool.reserve( n_thr );
    for( int t = 0 ; t < n_thr ; ++t )
     try {
      pool.emplace_back( chunk , t );
      }
     catch( const std::system_error & ) {
      for( ; t < n_thr ; ++t )
       chunk( t );
      }
    for( auto & th : pool )
     th.join();
    if( err )
     std::rethrow_exception( err );
    }

   // outer-stage scenario probabilities (optional)
   SMSpp_di_unipi_it::deserialize< double >(
    group , "SubBlockProbabilities" , f_sub_block_probabilities , true );
   if( ( ! f_sub_block_probabilities.empty() ) &&
       ( f_sub_block_probabilities.size() != f_number_scenarios ) )
    throw(std::invalid_argument( "MultiStageStochasticBlock::deserialize: "
     "'SubBlockProbabilities' has the wrong size." ) );
  }

  // AbstractPath(s) to the first-stage static here-and-now variables; the
  // group is optional, as an MSSB tying no first-stage variables across its
  // inner Blocks (e.g., a single inner Block) is well-defined, in which case
  // the outer non-anticipativity constraints are simply vacuous.
  auto static_path_group = group.getGroup( "StaticAbstractPath" );
  if( ! static_path_group.isNull() )
   AbstractPath::vector_deserialize( static_path_group ,
                                     v_paths_to_static_vars );

  auto dynamic_path_group = group.getGroup( "DynamicAbstractPath" );
  if( ! dynamic_path_group.isNull() )
   throw(std::invalid_argument( "MultiStageStochasticBlock::deserialize: "
    "cannot handle dynamic here-and-now variables right now." ) );

  // the outer-stage probabilities are the weights of the Objective of the
  // inner Block [see Block::set_objective_weight()], times the ones they
  // have read; nobody listens to them yet, hence the weight can be set
  if( ! f_sub_block_probabilities.empty() )
   for( Index l = 0 ; l < v_Block.size() ; ++l )
    if( v_Block[ l ] && ( f_sub_block_probabilities[ l ] != 1 ) )
     v_Block[ l ]->set_objective_weight( v_Block[ l ]->get_objective_weight()
                                         * f_sub_block_probabilities[ l ] );

  Block::deserialize( group );
 }

/** @} ---------------------------------------------------------------------*/
/*-------- METHODS FOR Saving / READING THE DATA ---------------------------*/
/*--------------------------------------------------------------------------*/
 /** @name Saving and reading the data of the MultiStageStochasticBlock
  *  @{ */

 void print( std::ostream & output , char vlvl = 0 ) const override;

 /// serialize a MultiStageStochasticBlock into a netCDF::NcGroup
 /** Serialize a MultiStageStochasticBlock into a netCDF::NcGroup with the
  * format explained in the comments of the deserialize() method. */

 void serialize( netCDF::NcGroup & group ) const override;

/*--------------------------------------------------------------------------*/

 /// returns the Block against which the here-and-now paths are resolved
 /** Overrides TwoStageStochasticBlock::get_first_stage_block() to descend to
  * the representative leaf Block of the inner subtree, where the first-stage
  * variables physically live. The descent is recursive through the virtual
  * itself, so it works for arbitrarily deep nesting (a
  * MultiStageStochasticBlock whose sub-Blocks are themselves
  * MultiStageStochasticBlock): if the inner Block is a
  * (Two/Multi)StageStochasticBlock, its own get_first_stage_block(0) is
  * followed; otherwise the inner Block (or its first sub-Block) is
  * returned. */

 Block * get_first_stage_block( Index scenario ) const override {
  auto inner = get_sub_Block( scenario );
  if( auto tssb = dynamic_cast< TwoStageStochasticBlock * >( inner ) )
   return( tssb->get_first_stage_block( 0 ) );
  const auto & nested = inner->get_nested_Blocks();
  return( nested.empty() ? inner : nested.front() );
  }

/*--------------------------------------------------------------------------*/

 /// returns the number of inner TwoStageStochasticBlock (outer-stage
 /// scenarios)

 Index get_number_sub_blocks( void ) const {
  return( get_number_scenarios() );
  }

/*--------------------------------------------------------------------------*/

 /// returns the number of leaves of the whole tree
 /** Each outer-stage scenario of a MultiStageStochasticBlock carries a whole
  * subtree, so the realizations are the leaves of all the subtrees together
  * and not the sub-Block, of which get_first_stage_block() returns one
  * representative each. The count is recursive, hence right for an
  * arbitrarily deep nesting. */

 Index get_number_leaves( void ) const override {
  Index n = 0;
  for( Index k = 0 ; k < get_number_scenarios() ; ++k ) {
   auto inner = get_sub_Block( k );
   if( auto tssb = dynamic_cast< TwoStageStochasticBlock * >( inner ) )
    n += tssb->get_number_leaves();
   else
    ++n;
   }
  return( n );
  }

/*--------------------------------------------------------------------------*/

 /// returns the Block of the \p leaf -th realization of the whole tree
 /** Flattens the subtrees into a single index, the leaves of subtree 0 first,
  * then those of subtree 1 and so on, and descends through the virtual itself
  * so that the order is well defined at any depth. Returns nullptr if \p leaf
  * is out of range. */

 Block * get_leaf_block( Index leaf ) const override {
  for( Index k = 0 ; k < get_number_scenarios() ; ++k ) {
   auto inner = get_sub_Block( k );
   auto tssb = dynamic_cast< TwoStageStochasticBlock * >( inner );
   const Index n = tssb ? tssb->get_number_leaves() : 1;
   if( leaf < n )
    return( tssb ? tssb->get_leaf_block( leaf )
                 : ( inner->get_nested_Blocks().empty()
                     ? inner : inner->get_nested_Blocks().front() ) );
   leaf -= n;
   }
  return( nullptr );
  }

/*--------------------------------------------------------------------------*/

 /// returns the probability of the \p leaf -th realization of the whole tree
 /** The joint probability of the \p leaf -th leaf, in the order of
  * get_leaf_block(): that of its outer-stage scenario (1 if there are no
  * SubBlockProbabilities) times its probability in the subtree, which is
  * the product of the weights of the Objective along its path [see
  * deserialize()]. Returns 0 if \p leaf is out of range. */

 double get_leaf_probability( Index leaf ) const override {
  for( Index k = 0 ; k < get_number_scenarios() ; ++k ) {
   auto tssb = dynamic_cast< TwoStageStochasticBlock * >( get_sub_Block( k ) );
   const Index n = tssb ? tssb->get_number_leaves() : 1;
   if( leaf < n ) {
    const double w = f_sub_block_probabilities.empty()
                     ? 1.0 : f_sub_block_probabilities[ k ];
    return( w * ( tssb ? tssb->get_leaf_probability( leaf ) : 1.0 ) );
    }
   leaf -= n;
   }
  return( 0 );
  }

/*--------------------------------------------------------------------------*/

 /// returns the outer-stage scenario probabilities (empty == equal weights)

 const std::vector< double > & get_sub_block_probabilities( void ) const {
  return( f_sub_block_probabilities );
  }

/** @} ---------------------------------------------------------------------*/
/*-------------------- OTHER INITIALIZATIONS -------------------------------*/
/*--------------------------------------------------------------------------*/
 /** @name Other initializations
  *  @{ */

 /// generate the objective of the MultiStageStochasticBlock
 /** Generates the objectives of all inner TwoStageStochasticBlock and lets
  * the base class aggregate them: the probabilities are the weights of the
  * Objective of the inner Block and of their leaves [see deserialize()], so
  * that every leaf counts with its joint probability. */

 void generate_objective( Configuration * objc = nullptr ) override;

/*--------------------------------------------------------------------------*/
 /// returns the nested Benders form of the multistage problem
 /** Returns a new AbstractBlock that describes the same problem as this one
  * in the form of a nested Benders decomposition [Birge, "Decomposition and
  * partitioning methods for multistage stochastic linear programs", Oper.
  * Res. 33(5) (1985), 989-1007], i.e., one in which a
  * BendersDecompositionSolver on the root has as subproblems Block in the
  * form that a BendersDecompositionSolver asks for in turn, and so on down
  * the tree. The form follows the tree of the stochastic Block: each of
  * them, this one being the root, is a Block of the form whose static
  * Variable are a single copy of the here-and-now Variable of its stage,
  * i.e., those of its here-and-now paths that are not of the stages above
  * (with the integrality of those of the first leaf), with their cost as
  * Objective, and, below the root, a continuous copy of the Variable of the
  * stages above, with the coupling
  * \f[
  *   u_j - z_j = 0
  * \f]
  * to their copies z in the Block above as dynamic FRowConstraint, or
  * u_j - z_j <= 0 everywhere if bit 1 of the
  * f_static_constraints_Configuration of the BlockConfig of this
  * MultiStageStochasticBlock (the root of the form) declares the recourse
  * monotone [see TwoStageStochasticBlock::get_Benders_form()]; since
  * SMS++ 0.9.0 the equality is the default, the inequality being always
  * used before. The Block of a MultiStageStochasticBlock has one sub-Block
  * per inner Block, weighted as that is in it, and the Block of a
  * TwoStageStochasticBlock has one sub-Block per leaf, which holds the leaf
  * and the coupling of its Variable of all the stages to their copies,
  * weighted as the ancestors of the leaf below the TwoStageStochasticBlock
  * [see TwoStageStochasticBlock::get_Benders_form()]. The
  * non-anticipativity of all the stages is then in the coupling, and the
  * costs of the here-and-now Variable have been taken out of the Objective
  * of the leaves. The cuts of a stage are read off the dual solution of the
  * sub-Block, hence they are those of Benders when its value is convex in
  * the Variable above, e.g., when the stages below are linear programs.
  *
  * As for a TwoStageStochasticBlock, the coupling u - z <= 0 makes the form
  * the problem only under the hypothesis of monotone recourse, at every
  * stage, which the bit declares: raising a Variable of a stage never
  * increases the value of the stages below. Where it does not hold (e.g.,
  * a declaration whose imbalance is paid both ways), the copy can stay
  * below its master, the non-anticipativity of that Variable is relaxed,
  * and the value of the form is a lower bound on that of this Block [see
  * TwoStageStochasticBlock::get_Benders_form()]. The hypothesis is not
  * checked.
  *
  * The leaves are moved into the returned AbstractBlock rather than copied,
  * hence this MultiStageStochasticBlock cannot be used until
  * give_back_Benders_form() has been called; the abstract representation
  * has to have been generated before. Returns nullptr, having touched
  * nothing, if an inner Block is not a TwoStageStochasticBlock (or a
  * MultiStageStochasticBlock), if there are no here-and-now Variable of the
  * first stage, or if the leaves below a stochastic Block do not all have
  * the same number of them for each stage. */

 AbstractBlock * get_Benders_form( void ) override;

/*--------------------------------------------------------------------------*/
 /// gives back what get_Benders_form() has taken, and deletes the form
 /** Puts each leaf back under its original father, writes the costs back
  * into the Objective of the leaves, and deletes \p form, which must be
  * the one returned by the last call to get_Benders_form() and must have no
  * Solver attached any longer. */

 void give_back_Benders_form( AbstractBlock * form ) override;

/** @} ---------------------------------------------------------------------*/
/*--------------------- PROTECTED PART OF THE CLASS ------------------------*/
/*--------------------------------------------------------------------------*/

 protected:

/*---------------------------- PROTECTED FIELDS  ---------------------------*/

 std::vector< double > f_sub_block_probabilities;
 ///< The outer-stage scenario probabilities (empty == implicit equal weights)

 MultiStageScenarioGenerator * f_scenario_tree = nullptr;
 ///< Shared scenario tree; non-null only for the shared-tree input format

 std::vector< Block * > v_NB_father;
 ///< the father of each leaf before get_Benders_form() moved it

 BendersCost v_NB_cost;
 ///< the terms of the costs taken out of the leaves by get_Benders_form()

 std::vector< Block * > v_NB_wrap;
 ///< the wrapper of each leaf in the form of get_Benders_form()

/*--------------------------------------------------------------------------*/
 /// the Variable of \p leaf of each stage of \p chain, a path of stochastic
 /// Block from this one down: those of the here-and-now paths of each, but
 /// those of the stages before
 static std::vector< std::vector< ColVariable * > > stage_variables(
		     Block * leaf ,
		     const std::vector< TwoStageStochasticBlock * > & chain );

 /// whether the subtree of the last Block of \p chain has a nested Benders
 /// form [see get_Benders_form()]
 bool check_Benders_level(
		 const std::vector< TwoStageStochasticBlock * > & chain );

 /// builds in \p b the level of the nested Benders form of the last Block
 /// of \p chain, coupled to the copies \p up of the master above
 void build_Benders_level(
		 const std::vector< TwoStageStochasticBlock * > & chain ,
		 AbstractBlock * b , const std::vector< ColVariable * > & up );

/*--------------------------------------------------------------------------*/

 SMSpp_insert_in_factory_h;

/*--------------------------------------------------------------------------*/

 }; // end( class MultiStageStochasticBlock )

/*--------------------------------------------------------------------------*/
/*--------------------------------------------------------------------------*/

}  // end( namespace SMSpp_di_unipi_it )

/*--------------------------------------------------------------------------*/

#endif /* MultiStageStochasticBlock.h included */

/*--------------------------------------------------------------------------*/
/*--------------- End File MultiStageStochasticBlock.h ---------------------*/
/*--------------------------------------------------------------------------*/
